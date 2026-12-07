/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

/**
 * @file afp_session.c
 * @brief AFP session authentication and login/logout commands
 */

#include "dsi_afp.h"
#include "dsi_afp_internal.h"
#include <stdio.h>
#include <string.h>

// =============================================================================
// Task 3: AFP command sequence
// =============================================================================

// 1. FPGetSrvrInfo (DSIGetStatus or DSICommand 0x0F)
// Note: DSIGetStatus (DSI_CMD_GET_STATUS = 3) is designed to run before
// DSIOpenSession. Calling it inside an active DSI session causes Netatalk to
// drop the request, resulting in timeout.
bool afp_get_srvr_info(afp_client_t *client, afp_server_info_t *info,
                       uint32_t timeout_ms) {
  printf("\n--- [Step 3-1] FPGetSrvrInfo (DSIGetStatus) ---\n");
  memset(info, 0, sizeof(afp_server_info_t));

  // DSIGetStatus (DSI_CMD_GET_STATUS = 3, no payload)
  if (!afp_transport_send_and_wait(client, DSI_CMD_GET_STATUS, NULL, 0, timeout_ms)) {
    printf("[AFP] DSIGetStatus send/wait failed\n");
    return false;
  }

  dsi_header_t *hdr = (dsi_header_t *)client->rx_buf;
  if (client->rx_dsi_error != 0) {
    printf("[AFP] DSIGetStatus failed with error: %ld\n",
           (long)client->rx_dsi_error);
    return false;
  }

  uint32_t data_len = ntohl(hdr->total_data_len);
  const uint8_t *payload = client->rx_buf + sizeof(dsi_header_t);
  if (!afp_parse_srvr_info(payload, data_len, info)) {
    return false;
  }
  afp_client_set_advertised_uams(client, info);
  return true;
}

// 2. FPLogin (Guest / No User Authent)
bool afp_login_guest(afp_client_t *client, const char *version,
                     uint32_t timeout_ms) {
  printf("\n--- [Step 3-2] FPLogin (Guest / No User Authent) ---\n");

  uint8_t payload[128];
  size_t idx = 0;

  // AFP Command: 0x12
  payload[idx++] = AFP_CMD_LOGIN;

  // AFP Version (Pascal String)
  uint8_t ver_len = (uint8_t)strlen(version);
  payload[idx++] = ver_len;
  memcpy(&payload[idx], version, ver_len);
  idx += ver_len;

  // UAM String (Pascal String): advertised Guest UAM or "No User Authent"
  const char *uam = (client && client->uam_guest_name[0] != '\0')
                        ? client->uam_guest_name
                        : AFP_UAM_NO_USER_AUTHENT;
  uint8_t uam_len = (uint8_t)strlen(uam);
  payload[idx++] = uam_len;
  memcpy(&payload[idx], uam, uam_len);
  idx += uam_len;

  // For Guest login, no additional credentials are required

  printf("[AFP] Logging in with Version=\"%s\", UAM=\"%s\" ...\n", version,
         uam);
  if (!afp_transport_send_and_wait(client, DSI_CMD_COMMAND, payload, idx, timeout_ms)) {
    printf("[AFP] FPLogin send/wait failed\n");
    return false;
  }

  if (client->rx_dsi_error != 0) {
    printf("[AFP] FPLogin FAILED with error: %ld", (long)client->rx_dsi_error);
    if (client->rx_dsi_error == AFPERR_BADUAM)
      printf(" (AFPERR_BADUAM: UAM not allowed)");
    if (client->rx_dsi_error == AFPERR_BADVERS)
      printf(" (AFPERR_BADVERS: Bad AFP version)");
    if (client->rx_dsi_error == AFPERR_NOTAUTH)
      printf(" (AFPERR_NOTAUTH: Not authorized)");
    printf("\n");
    return false;
  }

  printf("[AFP] FPLogin SUCCESS! Logged in as Guest.\n");
  return true;
}

// 2b. FPLogin (Cleartext Password: "Cleartxt Passwrd")
int32_t afp_login_cleartxt(afp_client_t *client, const char *version,
                           const char *username, const char *password,
                           uint32_t timeout_ms) {
  if (!client) {
    return AFPERR_PARAM;
  }

  const char *ver_str = (version && version[0] != '\0') ? version : "AFP2.2";

  // Automatically fall back to Guest login if username or password is empty
  if (!username || username[0] == '\0' || !password || password[0] == '\0') {
    printf("\n--- [Step 3-1] FPLogin (Credentials empty -> Fallback to Guest) ---\n");
    if (afp_login_guest(client, ver_str, timeout_ms)) {
      return AFP_OK;
    }
    return (client->rx_dsi_error != 0) ? client->rx_dsi_error : AFPERR_NOTAUTH;
  }

  const char *uam = (client && client->uam_cleartxt_name[0] != '\0')
                        ? client->uam_cleartxt_name
                        : AFP_UAM_CLEARTEXT;

  printf("\n--- [Step 3-1] FPLogin (UAM: \"%s\", User: \"%s\") ---\n",
         uam, username);

  uint8_t payload[128];
  memset(payload, 0, sizeof(payload));
  size_t idx = 0;

  // 1. AFP Command: 0x12 (AFP_CMD_LOGIN)
  payload[idx++] = AFP_CMD_LOGIN;

  // 2. AFP Version (Pascal String, e.g. "\x06AFP2.2")
  size_t ver_len_raw = strlen(ver_str);
  if (ver_len_raw == 0 || ver_len_raw > 31) {
    printf("[AFP] FPLogin invalid version string length\n");
    return AFPERR_BADVERS;
  }
  uint8_t ver_len = (uint8_t)ver_len_raw;
  payload[idx++] = ver_len;
  memcpy(&payload[idx], ver_str, ver_len);
  idx += ver_len;

  // 3. UAM String (Pascal String: advertised Cleartext UAM or "Cleartxt Passwrd")
  // Note: Netatalk etc/afpd/auth.c (afp_login) reads the UAM Pascal string
  // immediately following the Version Pascal string with no pad byte.
  uint8_t uam_len = (uint8_t)strlen(uam);
  payload[idx++] = uam_len;
  memcpy(&payload[idx], uam, uam_len);
  idx += uam_len;

  // 4. Username (Pascal String: 1-byte length + username characters)
  // Note: Netatalk etc/uams/uams_passwd.c (passwd_login) and uams_pam.c (pam_login)
  // read the username Pascal string immediately after the UAM string with no pad byte.
  size_t user_len_raw = strlen(username);
  if (user_len_raw == 0 || user_len_raw > 63) {
    printf("[AFP] FPLogin invalid username length (%zu)\n", user_len_raw);
    return AFPERR_PARAM;
  }
  uint8_t user_len = (uint8_t)user_len_raw;
  payload[idx++] = user_len;
  memcpy(&payload[idx], username, user_len);
  idx += user_len;

  // 5. Even-byte boundary alignment pad byte before Password:
  // In Netatalk (uams_passwd.c: passwd_login / uams_pam.c: pam_login), after
  // advancing ibuf past [1-byte user_len + user_len bytes], the server executes:
  //   if ((unsigned long)ibuf & 1) { ++ibuf; ibuflen--; }
  // Because the AFP command buffer starts on an even address (offset 0 = Command 0x12),
  // a 1-byte zero pad must be inserted when the current payload offset (idx) is odd.
  bool pad_added = false;
  if ((idx & 1) != 0) {
    payload[idx++] = 0x00;
    pad_added = true;
  }

  // 6. Password: Fixed 8-byte null-padded buffer (PASSWDLEN = 8 in Netatalk 2.x)
  uint8_t pass_buf[AFP_CLEARTXT_PASSWD_LEN];
  memset(pass_buf, 0, sizeof(pass_buf));
  size_t pass_len = strlen(password);
  if (pass_len > AFP_CLEARTXT_PASSWD_LEN) {
    pass_len = AFP_CLEARTXT_PASSWD_LEN;
  }
  memcpy(pass_buf, password, pass_len);
  memcpy(&payload[idx], pass_buf, AFP_CLEARTXT_PASSWD_LEN);
  idx += AFP_CLEARTXT_PASSWD_LEN;

  printf("[AFP] Logging in with Version=\"%s\", UAM=\"%s\", User=\"%s\" "
         "(user_len=%u, align_pad=%s, payload_len=%zu) ...\n",
         ver_str, uam, username, user_len, pad_added ? "1B" : "0B", idx);

  if (!afp_transport_send_and_wait(client, DSI_CMD_COMMAND, payload, idx, timeout_ms)) {
    printf("[AFP] FPLogin (Cleartxt Passwrd) send/wait failed\n");
    return (client->rx_dsi_error != 0) ? client->rx_dsi_error : AFPERR_MISC;
  }

  if (client->rx_dsi_error != 0) {
    int32_t err = client->rx_dsi_error;
    printf("[AFP] FPLogin (Cleartxt Passwrd) FAILED with error: %ld", (long)err);
    if (err == kAFP_BadUAM)
      printf(" (kAFP_BadUAM / AFPERR_BADUAM: UAM not enabled on server)");
    else if (err == kAFP_BadVersNum)
      printf(" (kAFP_BadVersNum / AFPERR_BADVERS: Bad AFP version)");
    else if (err == kAFP_UserNotAuth)
      printf(" (kAFP_UserNotAuth / kAFP_BadPassword / AFPERR_NOTAUTH: Invalid username or password)");
    else if (err == kAFP_ParamErr)
      printf(" (kAFP_ParamErr / AFPERR_PARAM: Parameter or alignment error)");
    else if (err == kAFP_PwdExpired)
      printf(" (kAFP_PwdExpired / AFPERR_PWDEXPR: Password expired)");
    else if (err == kAFP_PwdNeedsChange)
      printf(" (kAFP_PwdNeedsChange / AFPERR_PWDCHNG: Password change required)");
    else if (err == AFPERR_MAXSESS)
      printf(" (AFPERR_MAXSESS: Maximum server sessions reached)");
    else if (err == AFPERR_SHUTDOWN)
      printf(" (AFPERR_SHUTDOWN: Server is shutting down)");
    printf("\n");
    return err;
  }

  printf("[AFP] FPLogin SUCCESS! Authenticated via \"%s\" as user \"%s\".\n",
         uam, username);
  return AFP_OK;
}

// FPLogout (Command 0x14)
bool afp_logout(afp_client_t *client, uint32_t timeout_ms) {
  printf("\n--- [Step] FPLogout (Command 0x14) ---\n");
  uint8_t payload[2];
  payload[0] = AFP_CMD_LOGOUT; // 0x14
  payload[1] = 0x00;           // Pad byte

  if (!afp_transport_send_and_wait(client, DSI_CMD_COMMAND, payload, sizeof(payload),
                                   timeout_ms)) {
    printf("[AFP] FPLogout send/wait failed\n");
    return false;
  }

  if (client->rx_dsi_error != 0) {
    printf("[AFP] FPLogout error: %ld\n", (long)client->rx_dsi_error);
    return false;
  }
  printf("[AFP] FPLogout SUCCESS\n");
  return true;
}

bool afp_raw_login_command(afp_client_t *client, const uint8_t *cmd_buf,
                           uint16_t cmd_len, uint8_t *reply_buf,
                           uint16_t max_reply, uint16_t *out_reply_len,
                           int32_t *out_afp_err, uint32_t timeout_ms) {
  if (out_reply_len) {
    *out_reply_len = 0;
  }
  if (out_afp_err) {
    *out_afp_err = AFPERR_PARAM;
  }
  if (!client || !cmd_buf || cmd_len < 2u) {
    return false;
  }

  if (!afp_transport_send_and_wait(client, DSI_CMD_COMMAND, cmd_buf, cmd_len, timeout_ms)) {
    if (out_afp_err) {
      *out_afp_err = AFPERR_MISC;
    }
    return false;
  }

  if (out_afp_err) {
    *out_afp_err = client->rx_dsi_error;
  }

  dsi_header_t *hdr = (dsi_header_t *)client->rx_buf;
  uint32_t data_len = ntohl(hdr->total_data_len);
  const uint8_t *resp = client->rx_buf + sizeof(dsi_header_t);
  if (reply_buf != NULL && max_reply > 0u && data_len > 0u) {
    uint16_t copy_len = (data_len > (uint32_t)max_reply) ? max_reply : (uint16_t)data_len;
    memcpy(reply_buf, resp, copy_len);
    if (out_reply_len) {
      *out_reply_len = copy_len;
    }
  }
  return true;
}

