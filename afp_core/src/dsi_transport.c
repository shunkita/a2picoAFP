/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

/**
 * @file dsi_transport.c
 * @brief DSI TCP transport and session management
 */

#include "dsi_afp.h"
#include "dsi_afp_internal.h"
#include "asp_atp.h"
#include "asp_transport.h"
#include "net_mgr.h"
#include "pico/stdlib.h"
#include <stdio.h>
#include <string.h>

// =============================================================================
// lwIP callback functions
// =============================================================================

static err_t afp_tcp_connected_cb(void *arg, struct tcp_pcb *tpcb, err_t err) {
  (void)tpcb;
  afp_client_t *client = (afp_client_t *)arg;
  if (!client) {
    return ERR_OK;
  }
  if (err == ERR_OK) {
    printf("[DSI] TCP connected successfully to port %d\n",
           client->server_port);
    client->connected = true;
    client->conn_failed = false;
  } else {
    printf("[DSI] TCP connection failed with error: %d\n", err);
    client->connected = false;
    client->conn_failed = true;
  }
  return ERR_OK;
}

static void afp_tcp_err_cb(void *arg, err_t err) {
  afp_client_t *client = (afp_client_t *)arg;
  printf("[DSI] TCP error callback fired: %d\n", err);
  if (!client) {
    return;
  }
  /* lwIP has already freed the pcb before invoking tcp_err */
  client->pcb = NULL;
  client->connected = false;
  client->conn_failed = true;
}

static err_t afp_tcp_recv_cb(void *arg, struct tcp_pcb *tpcb, struct pbuf *p,
                             err_t err) {
  afp_client_t *client = (afp_client_t *)arg;

  if (p == NULL) {
    // Connection closed by peer
    printf("[DSI] TCP connection closed by peer\n");
    client->connected = false;
    return ERR_OK;
  }

  if (err != ERR_OK) {
    pbuf_free(p);
    return err;
  }

  // Update activity timestamp on receiving any data from server
  client->last_activity_us = time_us_64();

  // Copy received payload from pbuf chain to receive buffer
  struct pbuf *curr = p;
  while (curr != NULL) {
    size_t available = sizeof(client->rx_buf) - client->rx_len;
    size_t to_copy = (curr->len < available) ? curr->len : available;
    if (to_copy > 0) {
      memcpy(client->rx_buf + client->rx_len, curr->payload, to_copy);
      client->rx_len += to_copy;
    }
    curr = curr->next;
  }

  tcp_recved(tpcb, p->tot_len);
  pbuf_free(p);

  // Check if received packet is a DSITickle keep-alive from server
  if (client->rx_len >= sizeof(dsi_header_t)) {
    dsi_header_t *hdr = (dsi_header_t *)client->rx_buf;
    if (hdr->command == DSI_CMD_TICKLE) {
      size_t tickle_len = sizeof(dsi_header_t) + ntohl(hdr->total_data_len);
      if (client->rx_len >= tickle_len) {
        // Discard incoming tickle so it does not affect pending command replies
        memmove(client->rx_buf, client->rx_buf + tickle_len, client->rx_len - tickle_len);
        client->rx_len -= tickle_len;
        return ERR_OK;
      }
    }
  }

  // Check if received length is at least DSI header length (16 bytes)
  if (client->rx_len >= sizeof(dsi_header_t)) {
    dsi_header_t *hdr = (dsi_header_t *)client->rx_buf;
    uint32_t total_data_len = ntohl(hdr->total_data_len);
    size_t expected_total = sizeof(dsi_header_t) + total_data_len;

    if (client->rx_len >= expected_total) {
      client->rx_dsi_error = (int32_t)ntohl(hdr->error_code);
      client->rx_complete = true;
    }
  }

  return ERR_OK;
}

// =============================================================================
// Connection management
// =============================================================================

void afp_client_init(afp_client_t *client) {
  memset(client, 0, sizeof(afp_client_t));
  client->transport = AFP_TRANSPORT_DSI;
  client->next_request_id = 1;
  client->last_activity_us = time_us_64();
}

bool afp_connect(afp_client_t *client, const char *server_ip_str, uint16_t port,
                 uint32_t timeout_ms) {
  if (!ip4addr_aton(server_ip_str, ip_2_ip4(&client->server_ip))) {
    printf("[AFP] Invalid IP address format: %s\n", server_ip_str);
    return false;
  }
  client->transport = AFP_TRANSPORT_DSI;
  client->server_port = port;
  client->connected = false;
  client->conn_failed = false;
  client->rx_len = 0;
  client->rx_complete = false;

  net_mgr_lwip_lock();
  client->pcb = tcp_new_ip_type(IPADDR_TYPE_V4);
  if (!client->pcb) {
    net_mgr_lwip_unlock();
    printf("[AFP] Failed to allocate tcp_pcb\n");
    return false;
  }

  tcp_arg(client->pcb, client);
  tcp_err(client->pcb, afp_tcp_err_cb);
  tcp_recv(client->pcb, afp_tcp_recv_cb);

  printf("[AFP] Connecting to %s:%d ...\n", server_ip_str, port);
  err_t err =
      tcp_connect(client->pcb, &client->server_ip, port, afp_tcp_connected_cb);
  net_mgr_lwip_unlock();

  if (err != ERR_OK) {
    printf("[AFP] tcp_connect returned error: %d\n", err);
    afp_disconnect(client);
    return false;
  }

  // Wait for connection completion or timeout
  uint32_t start_time = to_ms_since_boot(get_absolute_time());
  while (!client->connected && !client->conn_failed) {
    net_mgr_poll();
    sleep_ms(10);
    if (to_ms_since_boot(get_absolute_time()) - start_time > timeout_ms) {
      printf("[AFP] Connection attempt timed out (%lu ms)\n", timeout_ms);
      afp_disconnect(client);
      return false;
    }
  }

  if (client->connected) {
    client->last_activity_us = time_us_64();
  }
  return client->connected;
}

void afp_disconnect(afp_client_t *client) {
  if (!client) {
    return;
  }
  if (client->transport == AFP_TRANSPORT_ASP) {
    (void)asp_close_session(client, 1000U);
    if (client->asp.wss_sock != 0) {
      asp_atp_free_socket(client->asp.wss_sock);
      client->asp.wss_sock = 0;
    }
  }
  net_mgr_lwip_lock();
  struct tcp_pcb *pcb = client->pcb;
  if (pcb) {
    client->pcb = NULL;
    tcp_arg(pcb, NULL);
    tcp_recv(pcb, NULL);
    tcp_err(pcb, NULL);
    if (tcp_close(pcb) != ERR_OK) {
      tcp_abort(pcb);
    }
  }
  net_mgr_lwip_unlock();
  client->connected = false;
  printf("[AFP] Disconnected from server\n");
}

// =============================================================================
// DSI packet transmit / receive core
// =============================================================================

bool dsi_send_and_wait(afp_client_t *client, uint8_t dsi_cmd,
                       const uint8_t *payload, size_t payload_len,
                       uint32_t timeout_ms) {
  if (!client->connected || !client->pcb) {
    printf("[DSI] Cannot send: not connected\n");
    return false;
  }

  // Reset receive state
  client->rx_len = 0;
  client->rx_complete = false;
  client->rx_dsi_error = 0;

  // Build DSI header
  uint16_t req_id = client->next_request_id++;
  dsi_header_t hdr;
  hdr.flags = DSI_FLAG_REQUEST;
  hdr.command = dsi_cmd;
  hdr.request_id = htons(req_id);
  if (dsi_cmd == DSI_CMD_WRITE) {
    hdr.write_offset = htonl(12); // Enclosed data offset: 12-byte AFP command header
  } else {
    hdr.write_offset = 0;
  }
  hdr.total_data_len = htonl((uint32_t)payload_len);
  hdr.reserved = 0;

  // Assemble transmit buffer
  size_t total_tx = sizeof(dsi_header_t) + payload_len;
  if (total_tx > sizeof(client->tx_buf)) {
    printf("[DSI] TX payload too large (%zu bytes)\n", total_tx);
    return false;
  }

  memcpy(client->tx_buf, &hdr, sizeof(dsi_header_t));
  if (payload_len > 0 && payload != NULL) {
    memcpy(client->tx_buf + sizeof(dsi_header_t), payload, payload_len);
  }

  // Send via lwIP
  net_mgr_lwip_lock();
  err_t err =
      tcp_write(client->pcb, client->tx_buf, total_tx, TCP_WRITE_FLAG_COPY);
  if (err == ERR_OK) {
    tcp_output(client->pcb);
  }
  net_mgr_lwip_unlock();

  if (err != ERR_OK) {
    printf("[DSI] tcp_write failed: %d\n", err);
    return false;
  }

  client->last_activity_us = time_us_64();

  // Wait for response
  uint32_t start_time = to_ms_since_boot(get_absolute_time());
  while (!client->rx_complete && client->connected) {
    net_mgr_poll();
    sleep_ms(2);
    if (to_ms_since_boot(get_absolute_time()) - start_time > timeout_ms) {
      printf("[DSI] Response wait timed out (%lu ms, rx_len=%zu)\n", timeout_ms,
             client->rx_len);
      return false;
    }
  }

  if (!client->connected) {
    printf("[DSI] Connection dropped while waiting for response\n");
    return false;
  }

  client->last_activity_us = time_us_64();
  return true;
}

bool dsi_send_tickle(afp_client_t *client) {
  if (!client || !client->connected || !client->pcb) {
    return false;
  }

  uint16_t req_id = client->next_request_id++;
  dsi_header_t hdr;
  hdr.flags = DSI_FLAG_REQUEST;
  hdr.command = DSI_CMD_TICKLE;
  hdr.request_id = htons(req_id);
  hdr.error_code = 0;
  hdr.total_data_len = 0;
  hdr.reserved = 0;

  net_mgr_lwip_lock();
  err_t err =
      tcp_write(client->pcb, &hdr, sizeof(dsi_header_t), TCP_WRITE_FLAG_COPY);
  if (err == ERR_OK) {
    tcp_output(client->pcb);
  }
  net_mgr_lwip_unlock();

  if (err != ERR_OK) {
    printf("[DSI] tcp_write tickle failed: %d\n", err);
    return false;
  }

  client->last_activity_us = time_us_64();
  return true;
}

void dsi_tickle_poll(afp_client_t *client) {
  if (!client || !client->connected || !client->pcb) {
    return;
  }

  uint64_t now = time_us_64();
  if (client->last_activity_us == 0) {
    client->last_activity_us = now;
    return;
  }

  if (now - client->last_activity_us >= 15000000ULL) { // 15 seconds
    printf("[DSI] Session idle >= 15s, sending DSITickle keep-alive...\n");
    dsi_send_tickle(client);
    client->last_activity_us = now;
  }
}

// =============================================================================
// Task 2: DSI session management
// =============================================================================

bool dsi_open_session(afp_client_t *client, uint32_t timeout_ms) {
  printf("\n--- [Step 2] DSIOpenSession ---\n");

  // Option: DSI_OPT_ATTN_QUANTUM (4 bytes, 1024 = 0x00000400)
  uint8_t payload[6];
  payload[0] = DSI_OPT_ATTN_QUANTUM;
  payload[1] = 0x04;
  write_be32(&payload[2], 1024);

  if (!dsi_send_and_wait(client, DSI_CMD_OPEN_SESSION, payload, sizeof(payload),
                         timeout_ms)) {
    printf("[DSI] DSIOpenSession send/wait failed\n");
    return false;
  }

  dsi_header_t *hdr = (dsi_header_t *)client->rx_buf;
  if (hdr->flags != DSI_FLAG_REPLY || hdr->command != DSI_CMD_OPEN_SESSION) {
    printf("[DSI] Invalid reply header: flags=0x%02X, cmd=%d\n", hdr->flags,
           hdr->command);
    return false;
  }

  if (client->rx_dsi_error != 0) {
    printf("[DSI] DSIOpenSession failed with server error: %ld\n",
           client->rx_dsi_error);
    return false;
  }

  // Parse options
  uint32_t data_len = ntohl(hdr->total_data_len);
  const uint8_t *opt_ptr = client->rx_buf + sizeof(dsi_header_t);
  size_t offset = 0;

  printf("[DSI] Session opened successfully! Options length = %lu bytes\n",
         data_len);
  while (offset + 2 <= data_len) {
    uint8_t opt_type = opt_ptr[offset];
    uint8_t opt_len = opt_ptr[offset + 1];
    offset += 2;

    if (offset + opt_len > data_len)
      break;

    if (opt_type == DSI_OPT_SERV_QUANTUM && opt_len == 4) {
      client->server_quantum = read_be32(&opt_ptr[offset]);
      printf("  - Server Request Quantum: %lu bytes\n", client->server_quantum);
    } else if (opt_type == DSI_OPT_ATTN_QUANTUM && opt_len == 4) {
      uint32_t attn = read_be32(&opt_ptr[offset]);
      printf("  - Attention Quantum: %lu bytes\n", attn);
    } else {
      printf("  - Option 0x%02X (len %d)\n", opt_type, opt_len);
    }
    offset += opt_len;
  }

  return true;
}

bool dsi_close_session(afp_client_t *client, uint32_t timeout_ms) {
  printf("[DSI] Sending DSICloseSession ...\n");
  return dsi_send_and_wait(client, DSI_CMD_CLOSE_SESSION, NULL, 0, timeout_ms);
}

// =============================================================================
// Hexdump display function
// =============================================================================

void afp_hexdump(const void *data, size_t size) {
    const uint8_t *p = (const uint8_t *)data;
    char ascii[17];
    ascii[16] = '\0';

    printf("         00 01 02 03 04 05 06 07  08 09 0A 0B 0C 0D 0E 0F  | 0123456789ABCDEF |\n");
    printf("--------+-------------------------------------------------+------------------+\n");

    for (size_t i = 0; i < size; i++) {
        if (i % 16 == 0) {
            printf("%08zX: ", i);
        }

        printf("%02X ", p[i]);
        ascii[i % 16] = isprint(p[i]) ? p[i] : '.';

        if (i % 16 == 7) {
            printf(" ");
        }

        if (i % 16 == 15) {
            printf(" | %s |\n", ascii);
        }
    }

    // Padding for the last line
    size_t rem = size % 16;
    if (rem > 0) {
        for (size_t i = rem; i < 16; i++) {
            printf("   ");
            if (i == 7) printf(" ");
            ascii[i] = ' ';
        }
        printf(" | %s |\n", ascii);
    }
    printf("------------------------------------------------------------------------------\n");
}

