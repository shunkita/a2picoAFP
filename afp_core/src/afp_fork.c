/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

/**
 * @file afp_fork.c
 * @brief AFP fork I/O operations
 */

#include "dsi_afp.h"
#include "dsi_afp_internal.h"
#include <stdio.h>
#include <string.h>

#define AFP_RSRC_TRACK_MAX 16U

typedef struct {
  bool used;
  uint16_t refnum;
} afp_rsrc_fork_track_t;

static afp_rsrc_fork_track_t s_rsrc_protected_forks[AFP_RSRC_TRACK_MAX];

static void rsrc_track_add(uint16_t refnum) {
  if (refnum == 0) return;
  for (size_t i = 0; i < AFP_RSRC_TRACK_MAX; i++) {
    if (s_rsrc_protected_forks[i].used && s_rsrc_protected_forks[i].refnum == refnum) {
      return;
    }
  }
  for (size_t i = 0; i < AFP_RSRC_TRACK_MAX; i++) {
    if (!s_rsrc_protected_forks[i].used) {
      s_rsrc_protected_forks[i].used = true;
      s_rsrc_protected_forks[i].refnum = refnum;
      return;
    }
  }
}

static void rsrc_track_remove(uint16_t refnum) {
  for (size_t i = 0; i < AFP_RSRC_TRACK_MAX; i++) {
    if (s_rsrc_protected_forks[i].used && s_rsrc_protected_forks[i].refnum == refnum) {
      s_rsrc_protected_forks[i].used = false;
      s_rsrc_protected_forks[i].refnum = 0;
      return;
    }
  }
}

static bool rsrc_track_has(uint16_t refnum) {
  for (size_t i = 0; i < AFP_RSRC_TRACK_MAX; i++) {
    if (s_rsrc_protected_forks[i].used && s_rsrc_protected_forks[i].refnum == refnum) {
      return true;
    }
  }
  return false;
}

// 4. FPOpenFork (Open Data or Resource Fork with Directory ID, fork type, and access mode)
bool afp_open_fork_ex(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                      const char *path, uint8_t fork_type, uint16_t access_mode,
                      uint16_t *ofrefnum, uint32_t timeout_ms) {
  printf("\n--- [Step 3-4] FPOpenFork (Vol: 0x%04X, Dir: %lu, Fork: 0x%02X, Mode: 0x%04X, Target File: \"%s\") ---\n",
         vol_id, (unsigned long)dir_id, fork_type, access_mode, path);

  bool has_rsrc = false;
  if (fork_type == AFP_FORK_DATA) {
    has_rsrc = afp_check_file_has_rsrc_fork(client, vol_id, dir_id, path, timeout_ms);
    if (has_rsrc && (access_mode & AFP_ACCESS_WRITE) != 0) {
      printf("[AFP] Write open blocked for Mac resource-fork file \"%s\"\n", path);
      client->rx_dsi_error = AFPERR_VLOCK;
      return false;
    }
  }

  uint8_t payload[128];
  size_t idx = 0;

  // AFP Command: 0x1A (afp_openfork)
  payload[idx++] = AFP_CMD_OPEN_FORK; // 0x1A

  // Fork Type: 0x00 (Data Fork) or 0x80 (Resource Fork)
  payload[idx++] = fork_type;

  // Volume ID (uint16_t)
  write_be16(&payload[idx], vol_id);
  idx += 2;

  // Directory ID
  write_be32(&payload[idx], dir_id);
  idx += 4;

  // File Bitmap: 0x0000 (no parameter reply requested)
  write_be16(&payload[idx], 0x0000);
  idx += 2;

  // Access Mode
  write_be16(&payload[idx], access_mode);
  idx += 2;

  // Path Type: 0x02 (Long Name)
  payload[idx++] = AFP_PATHTYPE_LONG;

  // Path Name (Pascal String)
  uint8_t path_len = (uint8_t)strlen(path);
  payload[idx++] = path_len;
  memcpy(&payload[idx], path, path_len);
  idx += path_len;

  printf("[AFP] Opening Fork (0x%02X) for \"%s\" in Vol ID 0x%04X (DirID: %lu) ...\n",
         fork_type, path, vol_id, (unsigned long)dir_id);
  if (!afp_transport_send_and_wait(client, DSI_CMD_COMMAND, payload, idx, timeout_ms)) {
    printf("[AFP] FPOpenFork send/wait failed\n");
    return false;
  }

  if (client->rx_dsi_error != 0) {
    printf("[AFP] FPOpenFork FAILED with error: %ld", (long)client->rx_dsi_error);
    if (client->rx_dsi_error == AFPERR_NOOBJ)
      printf(" (AFPERR_NOOBJ: File not found)");
    if (client->rx_dsi_error == AFPERR_ACCESS)
      printf(" (AFPERR_ACCESS: Permission denied)");
    if (client->rx_dsi_error == AFPERR_BADTYPE)
      printf(" (AFPERR_BADTYPE: Is a directory)");
    printf("\n");
    return false;
  }

  dsi_header_t *hdr = (dsi_header_t *)client->rx_buf;
  uint32_t data_len = ntohl(hdr->total_data_len);
  const uint8_t *resp = client->rx_buf + sizeof(dsi_header_t);

  if (data_len < 4) {
    printf("[AFP] FPOpenFork response too short (%lu bytes)\n",
           (unsigned long)data_len);
    return false;
  }

  uint16_t resp_bitmap = read_be16(&resp[0]);
  uint16_t refnum = read_be16(&resp[2]);

  printf("[AFP] FPOpenFork SUCCESS! OForkRefNum: 0x%04X (%d) (returned bitmap: "
         "0x%04X)\n",
         refnum, refnum, resp_bitmap);
  client->fork_ref_num = refnum;
  if (has_rsrc) {
    rsrc_track_add(refnum);
  }
  if (ofrefnum)
    *ofrefnum = refnum;
  return true;
}

bool afp_open_fork_did_mode(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                            const char *path, uint16_t access_mode, uint16_t *ofrefnum,
                            uint32_t timeout_ms) {
  return afp_open_fork_ex(client, vol_id, dir_id, path, AFP_FORK_DATA,
                          access_mode, ofrefnum, timeout_ms);
}

// FPOpenFork (Read/Write default wrapper)
bool afp_open_fork_did(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                       const char *path, uint16_t *ofrefnum, uint32_t timeout_ms) {
  return afp_open_fork_did_mode(client, vol_id, dir_id, path,
                                AFP_ACCESS_READ | AFP_ACCESS_WRITE, ofrefnum, timeout_ms);
}

// FPOpenFork backward-compatible wrapper (Root directory)
bool afp_open_fork(afp_client_t *client, uint16_t vol_id, const char *path,
                   uint16_t *ofrefnum, uint32_t timeout_ms) {
  return afp_open_fork_did(client, vol_id, AFP_DIRDID_ROOT, path, ofrefnum, timeout_ms);
}

// 5. FPRead (Read Fork)
bool afp_read(afp_client_t *client, uint16_t ofrefnum, uint32_t offset,
              uint32_t req_count, uint8_t *out_buf, size_t *actual_len,
              uint32_t timeout_ms) {
  printf("\n--- [Step 3-5] FPRead (ForkRef: 0x%04X, Offset: %lu, Count: %lu) "
         "---\n",
         ofrefnum, (unsigned long)offset, (unsigned long)req_count);

  uint8_t payload[32];
  size_t idx = 0;

  // AFP Command: 0x1B (Netatalk: afp_read)
  // Note: Netatalk postauth_switch[27] is afp_read (0x1B). 0x1F is
  // afp_setforkparams; 0x30 is 64-bit afp_read_ext.
  payload[idx++] = AFP_CMD_READ; // 0x1B
  payload[idx++] = 0x00;         // Pad byte

  // OForkRefNum (uint16_t)
  write_be16(&payload[idx], ofrefnum);
  idx += 2;

  // Offset (uint32_t)
  write_be32(&payload[idx], offset);
  idx += 4;

  // ReqCount (uint32_t)
  write_be32(&payload[idx], req_count);
  idx += 4;

  // nlmask / nlchar are 0
  payload[idx++] = 0x00;
  payload[idx++] = 0x00;

  printf("[AFP] Sending FPRead request (cmd=0x%02X) ...\n", AFP_CMD_READ);
  if (!afp_transport_send_and_wait(client, DSI_CMD_COMMAND, payload, idx, timeout_ms)) {
    printf("[AFP] FPRead send/wait failed\n");
    return false;
  }

  // Consider data read successful if AFP_OK (0) or AFPERR_EOF (-5009)
  if (client->rx_dsi_error != 0 && client->rx_dsi_error != AFPERR_EOF) {
    printf("[AFP] FPRead FAILED with error: %ld\n", (long)client->rx_dsi_error);
    return false;
  }

  dsi_header_t *hdr = (dsi_header_t *)client->rx_buf;
  uint32_t read_bytes = ntohl(hdr->total_data_len);
  const uint8_t *data_ptr = client->rx_buf + sizeof(dsi_header_t);

  printf("[AFP] FPRead SUCCESS! Received %lu bytes (DSI Status: %ld%s)\n",
         (unsigned long)read_bytes, (long)client->rx_dsi_error,
         (client->rx_dsi_error == AFPERR_EOF) ? " [EOF reached]" : " [OK]");

  if (actual_len)
    *actual_len = read_bytes;

  size_t copy_len = (read_bytes < req_count) ? read_bytes : req_count;
  if (out_buf && copy_len > 0) {
    memcpy(out_buf, data_ptr, copy_len);
  }

  return true;
}

// 6. FPCloseFork (Close Open Fork)
bool afp_close_fork(afp_client_t *client, uint16_t ofrefnum,
                    uint32_t timeout_ms) {
  printf("\n--- [Step 3-6a] FPCloseFork (ForkRef: 0x%04X) ---\n", ofrefnum);

  uint8_t payload[4];
  // AFP Command: 0x04 (Netatalk: afp_closefork)
  // Note: In Netatalk / AFP specification, afp_closefork is Command $04;
  // Command $14 is afp_logout.
  payload[0] = AFP_CMD_CLOSE_FORK; // 0x04
  payload[1] = 0x00;               // Pad byte
  write_be16(&payload[2], ofrefnum);

  printf("[AFP] Closing fork 0x%04X (cmd=0x%02X) ...\n", ofrefnum,
         AFP_CMD_CLOSE_FORK);
  if (!afp_transport_send_and_wait(client, DSI_CMD_COMMAND, payload, sizeof(payload),
                         timeout_ms)) {
    printf("[AFP] FPCloseFork send/wait failed\n");
    return false;
  }

  if (client->rx_dsi_error != 0) {
    printf("[AFP] FPCloseFork FAILED with error: %ld\n",
           (long)client->rx_dsi_error);
    return false;
  }

  printf("[AFP] FPCloseFork SUCCESS! Fork 0x%04X closed.\n", ofrefnum);
  rsrc_track_remove(ofrefnum);
  if (client->fork_ref_num == ofrefnum) {
    client->fork_ref_num = 0;
  }
  return true;
}

bool afp_write_fork(afp_client_t *client, uint16_t ofork_ref, uint32_t offset,
                    const uint8_t *data, size_t len, size_t *actual_written,
                    uint32_t timeout_ms) {
    if (!client) {
        return false;
    }
    if (rsrc_track_has(ofork_ref)) {
        client->rx_dsi_error = AFPERR_VLOCK;
        return false;
    }

    printf("\n--- [Step AFP] FPWrite (ForkRef: 0x%04X, Offset: %lu, ReqCount: %zu) ---\n",
           ofork_ref, (unsigned long)offset, len);

    if (len > 512) {
        printf("[AFP] FPWrite: len %zu exceeds maximum 512 bytes\n", len);
        return false;
    }

    uint8_t payload[12 + 512];
    size_t idx = 0;

    // AFP Command: 0x21 (33 = FPWrite)
    payload[idx++] = AFP_CMD_WRITE; // 0x21
    payload[idx++] = 0x00;          // Flag byte (0x00: start from start of file)
    write_be16(&payload[idx], ofork_ref);
    idx += 2;
    write_be32(&payload[idx], offset);
    idx += 4;
    write_be32(&payload[idx], (uint32_t)len);
    idx += 4;

    if (data && len > 0) {
        memcpy(&payload[idx], data, len);
        idx += len;
    }

    printf("[AFP] Sending FPWrite request (opcode=0x%02X, total_len=%zu) via DSIWrite (0x%02X) ...\n",
           AFP_CMD_WRITE, idx, DSI_CMD_WRITE);
    if (!afp_transport_send_and_wait(client, DSI_CMD_WRITE, payload, idx, timeout_ms)) {
        printf("[AFP] FPWrite send/wait failed\n");
        return false;
    }

    if (client->rx_dsi_error != 0) {
        printf("[AFP] FPWrite FAILED with error: %ld\n", (long)client->rx_dsi_error);
        return false;
    }

    printf("[AFP] FPWrite SUCCESS! %zu bytes written.\n", len);
    if (actual_written) {
        *actual_written = len;
    }
    return true;
}

bool afp_flush_fork(afp_client_t *client, uint16_t ofork_ref, uint32_t timeout_ms) {
    if (!client) {
        return false;
    }

    printf("\n--- [Step AFP] FPFlushFork (ForkRef: 0x%04X) ---\n", ofork_ref);

    uint8_t payload[4];
    payload[0] = AFP_CMD_FLUSH_FORK;               // 0x0B
    payload[1] = 0x00;                             // Pad
    write_be16(&payload[2], ofork_ref);

    printf("[AFP] Sending FPFlushFork request (opcode=0x%02X) ...\n",
           AFP_CMD_FLUSH_FORK);
    if (!afp_transport_send_and_wait(client, DSI_CMD_COMMAND, payload, sizeof(payload), timeout_ms)) {
        printf("[AFP] FPFlushFork send/wait failed\n");
        return false;
    }

    if (client->rx_dsi_error != 0) {
        printf("[AFP] FPFlushFork FAILED with error: %ld\n", (long)client->rx_dsi_error);
        return false;
    }

    printf("[AFP] FPFlushFork SUCCESS! Fork 0x%04X flushed.\n", ofork_ref);
    return true;
}

bool afp_get_fork_len(afp_client_t *client, uint16_t ofork_ref,
                      uint32_t *out_len, uint32_t timeout_ms) {
    if (!client || ofork_ref == 0) {
        return false;
    }

    uint8_t payload[16];
    size_t idx = 0;

    payload[idx++] = AFP_CMD_GET_FORK_PARAMS; // 0x0E
    payload[idx++] = 0x00;                    // Pad byte
    write_be16(&payload[idx], ofork_ref);
    idx += 2;
    write_be16(&payload[idx], 0x0200);        // Bitmap: Data fork length (kFPDataForkLenBit = 0x0200)
    idx += 2;

    if (!afp_transport_send_and_wait(client, DSI_CMD_COMMAND, payload, idx, timeout_ms)) {
        return false;
    }

    if (client->rx_dsi_error != 0) {
        return false;
    }

    dsi_header_t *hdr = (dsi_header_t *)client->rx_buf;
    uint32_t total_len = ntohl(hdr->total_data_len);
    const uint8_t *resp = client->rx_buf + sizeof(dsi_header_t);

    if (total_len < 6) {
        return false;
    }

    uint16_t ret_bitmap = read_be16(&resp[0]);
    if ((ret_bitmap & 0x0200) == 0) {
        return false;
    }

    uint32_t fork_len = read_be32(&resp[2]);
    if (out_len) {
        *out_len = fork_len;
    }
    return true;
}

bool afp_set_fork_len(afp_client_t *client, uint16_t ofork_ref,
                      uint32_t new_len, uint32_t timeout_ms) {
    if (!client || ofork_ref == 0) {
        return false;
    }
    if (rsrc_track_has(ofork_ref)) {
        client->rx_dsi_error = AFPERR_VLOCK;
        return false;
    }

    printf("\n--- [Step AFP] FPSetForkParms (OForkRef: 0x%04X, NewLen: %lu) ---\n",
           ofork_ref, (unsigned long)new_len);

    uint8_t payload[16];
    size_t idx = 0;

    payload[idx++] = AFP_CMD_SET_FORK_PARAMS; // 0x1F
    payload[idx++] = 0x00;                    // Pad byte
    write_be16(&payload[idx], ofork_ref);
    idx += 2;
    write_be16(&payload[idx], 0x0200);        // Bitmap: Data fork length (kFPDataForkLenBit = 0x0200)
    idx += 2;
    write_be32(&payload[idx], new_len);
    idx += 4;

    if (!afp_transport_send_and_wait(client, DSI_CMD_COMMAND, payload, idx, timeout_ms)) {
        printf("[AFP] FPSetForkParms send/wait failed\n");
        return false;
    }

    if (client->rx_dsi_error != 0) {
        printf("[AFP] FPSetForkParms FAILED with error: %ld\n", (long)client->rx_dsi_error);
        return false;
    }

    printf("[AFP] FPSetForkParms SUCCESS: OForkRef 0x%04X set to %lu bytes\n",
           ofork_ref, (unsigned long)new_len);
    return true;
}

bool afp_byte_range_lock(afp_client_t *client, uint16_t ofork_ref,
                         uint8_t flags, uint32_t offset, uint32_t length,
                         uint32_t *out_range_start, uint32_t timeout_ms) {
    if (!client || ofork_ref == 0) {
        return false;
    }

    uint8_t payload[12];
    payload[0] = AFP_CMD_BYTE_LOCK;
    payload[1] = flags;
    write_be16(&payload[2], ofork_ref);
    write_be32(&payload[4], offset);
    write_be32(&payload[8], length);

    if (!afp_transport_send_and_wait(client, DSI_CMD_COMMAND, payload, sizeof(payload), timeout_ms)) {
        return false;
    }
    if (client->rx_dsi_error != 0) {
        return false;
    }

    dsi_header_t *hdr = (dsi_header_t *)client->rx_buf;
    uint32_t total_len = ntohl(hdr->total_data_len);
    const uint8_t *resp = client->rx_buf + sizeof(dsi_header_t);
    if (out_range_start) {
        *out_range_start = (total_len >= 4u) ? read_be32(&resp[0]) : offset;
    }
    return true;
}

