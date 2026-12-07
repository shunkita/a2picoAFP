/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#ifndef A2PICO_HOST_TEST
#include "bootstrap_bin.h"
#include "hardware/structs/sio.h"
#include "hardware/sync.h"
#else
static inline void __dmb(void) { __asm__ volatile("" ::: "memory"); }
#endif
#include "afp_config.h"
#include "dsi_afp.h"
#include "board.h"
#include "boot_atinit.h"
#include "config_ui.h"
#include "mli_rpc_defs.h"
#include "mli_core.h"
#include "mli_dispatch.h"
#include "mli_internal.h"
#include "unit_alloc.h"
#include "volume_match.h"

__attribute__((weak)) mli_rpc_context_t g_mli_rpc_ctx = {0};
__attribute__((weak)) void mli_file_close_all(void) {}
__attribute__((weak)) uint8_t mli_file_flush_all(void) { return MLI_ERR_OK; }
__attribute__((weak)) void mli_set_pfi_session_info(const char *server_name,
                                                    const char *zone_name,
                                                    const char *user_prefix,
                                                    uint16_t afp_version) {
  (void)server_name;
  (void)zone_name;
  (void)user_prefix;
  (void)afp_version;
}
__attribute__((weak)) void mli_set_src_path(const char *path) { (void)path; }
__attribute__((weak)) volatile bool g_hw_reset_pending = false;
__attribute__((weak)) void afp_session_mgr_reset(void) {}
__attribute__((weak)) void config_ui_reset_for_retry(void) {}
__attribute__((weak)) void board_set_bypass_vector(uint8_t lo, uint8_t hi) {
  (void)lo;
  (void)hi;
}

void mli_core_perform_hw_reset(void) {
  g_hw_reset_pending = false;
  __dmb();
  afp_session_mgr_reset();
  mli_file_close_all();
  volume_match_clear_all();
  mli_set_volume_name("");
  mli_set_afp_client(NULL, 0);
  mli_set_prefix_str("");
  mli_set_prefix_sync_state(false, 0x00, false, 0x00);
  mli_core_set_mounted_volumes(NULL, NULL, 0);
  mli_set_pfi_session_info("", "*", "", 0x0000u);
  mli_set_src_path("");
  board_set_bypass_vector(0x00, 0x00);
  config_ui_reset_for_retry();
}
__attribute__((weak)) bool afp_boot_connect_and_mount(void) { return false; }
__attribute__((weak)) uint8_t config_ui_process(uint8_t key, uint8_t *screen_buffer_960) {
  (void)key;
  (void)screen_buffer_960;
  return CONFIG_RET_QUIT;
}

/* Raw parameter block byte sizes for Call IDs $C0..$D1 (matches mli_dispatch.c)
 */


static uint16_t s_pending_vol_ids[MAX_PRODOS_DEVICES];
static char     s_pending_vol_names[MAX_PRODOS_DEVICES][16];
static uint8_t  s_pending_mount_count = 0;

void mli_core_set_mounted_volumes(const uint16_t *vol_ids,
                                  const char *const *vol_names,
                                  uint8_t count) {
  if (vol_ids == NULL || vol_names == NULL || count == 0) {
    s_pending_mount_count = 0;
    return;
  }
  if (count > MAX_PRODOS_DEVICES) {
    count = MAX_PRODOS_DEVICES;
  }
  for (uint8_t i = 0; i < count; i++) {
    s_pending_vol_ids[i] = vol_ids[i];
    if (vol_names[i] != NULL) {
      strncpy(s_pending_vol_names[i], vol_names[i],
              sizeof(s_pending_vol_names[i]) - 1);
      s_pending_vol_names[i][sizeof(s_pending_vol_names[i]) - 1] = '\0';
    } else {
      s_pending_vol_names[i][0] = '\0';
    }
  }
  s_pending_mount_count = count;
}

static prodos_dev_info_t s_host_devs = { .devcnt = PRODOS_DEVCNT_EMPTY };

const void *mli_get_host_devs(void) {
  return &s_host_devs;
}

uint8_t mli_core_handle_register_unit_multi(const uint8_t *req_buf,
                                            uint16_t req_len,
                                            uint8_t *out_units,
                                            uint8_t max_units) {
  uint8_t reg_count = 0;
  prodos_dev_info_t host_devs;
  memset(&host_devs, 0, sizeof(host_devs));

  uint16_t cache_off = 1;
  if (req_buf != NULL && req_len >= 1) {
    host_devs.devcnt = req_buf[0];

    if (host_devs.devcnt != PRODOS_DEVCNT_EMPTY &&
        host_devs.devcnt <= PRODOS_DEVCNT_MAX) {
      uint8_t count = (uint8_t)(host_devs.devcnt + 1);
      uint16_t avail = (uint16_t)(req_len - 1);
      if (count > avail) {
        count = (uint8_t)avail;
      }
      if (count > MAX_PRODOS_DEVICES) {
        count = MAX_PRODOS_DEVICES;
      }
      for (uint8_t i = 0; i < count; i++) {
        host_devs.devlst[i] = req_buf[1 + i];
      }
      cache_off = (uint16_t)(1 + count);
    }
    s_host_devs = host_devs;

    if (req_len > cache_off) {
      uint16_t raw_local_len = req_buf[cache_off];
      uint16_t avail_cache = (uint16_t)(req_len - (cache_off + 1));
      uint16_t local_len = (raw_local_len > avail_cache) ? avail_cache : raw_local_len;
      if (local_len > MLI_LOCAL_ONLINE_MAX_BYTES) {
        local_len = MLI_LOCAL_ONLINE_MAX_BYTES;
      }
      local_len = (uint16_t)(local_len & ~0x0Fu);
      mli_set_local_online_cache(
          (local_len > 0) ? &req_buf[cache_off + 1] : NULL, local_len);

      uint16_t vec_off = (uint16_t)(cache_off + 1 + raw_local_len);
      if (raw_local_len <= avail_cache && req_len >= (uint16_t)(vec_off + 2)) {
        board_set_bypass_vector(req_buf[vec_off], req_buf[vec_off + 1]);
      }
    } else {
      mli_set_local_online_cache(NULL, 0);
    }
  } else {
    mli_set_local_online_cache(NULL, 0);
  }

  if (req_buf != NULL && req_len >= 1 && mli_get_afp_client() != NULL &&
      out_units != NULL && max_units > 0) {
    a2pico_init_unit_pool();
    volume_match_clear_all();

    if (s_pending_mount_count > 0) {
      uint8_t limit = s_pending_mount_count;
      if (limit > max_units) {
        limit = max_units;
      }
      for (uint8_t i = 0; i < limit; i++) {
        if (s_pending_vol_ids[i] == 0 || s_pending_vol_names[i][0] == '\0') {
          continue;
        }
        unit_alloc_result_t res = a2pico_allocate_unit_num(&host_devs);
        if (!res.success || res.allocated_unit_num == 0) {
          break;
        }
        out_units[reg_count++] = res.allocated_unit_num;
        volume_match_register_volume(res.allocated_unit_num,
                                     s_pending_vol_ids[i],
                                     s_pending_vol_names[i]);
      }
      if (reg_count > 0) {
        mli_set_unit_num(out_units[0]);
      }
    } else {
      uint16_t vol_id = mli_get_afp_vol_id();
      const char *vol_name = mli_get_volume_name();
      if (vol_id != 0 && vol_name != NULL && vol_name[0] != '\0') {
        unit_alloc_result_t res = a2pico_allocate_unit_num(&host_devs);
        if (res.success && res.allocated_unit_num != 0) {
          out_units[0] = res.allocated_unit_num;
          reg_count = 1;
          mli_set_unit_num(out_units[0]);
          volume_match_register_volume(out_units[0], vol_id, vol_name);
        }
      }
    }
  }

  return reg_count;
}

uint8_t mli_core_handle_register_unit(const uint8_t *req_buf,
                                      uint16_t req_len) {
  uint8_t unit = 0x00;
  uint8_t cnt = mli_core_handle_register_unit_multi(req_buf, req_len, &unit, 1);
  return (cnt > 0) ? unit : 0x00;
}

void mli_core_init(void) {
    g_board_status = g_core0_ready ? BOARD_STATUS_READY : BOARD_STATUS_BUSY;
}

#define BOOT_PRODOS_BUF_MAX 28672U
static uint8_t s_boot_prodos_buf[BOOT_PRODOS_BUF_MAX];
static uint32_t s_boot_prodos_size = 0;

static uint8_t boot_afp_detail_code(const afp_client_t *client) {
    if (!client || !client->connected) {
        return 0xFE;
    }
    int32_t dsi_err = client->rx_dsi_error;
    if (dsi_err < 0) {
        int32_t mag = -dsi_err;
        if (mag >= 5000 && mag <= 5250) {
            return (uint8_t)(mag - 5000);
        }
        return 0xFB;
    }
    if (dsi_err == 0) {
        return 0xFD;
    }
    return 0xFC;
}

uint16_t mli_core_boot_prodos_chunk(const uint8_t *req_buf, uint16_t req_len) {
    afp_client_t *client = (afp_client_t *)mli_get_afp_client();
    uint16_t vol_id = mli_get_afp_vol_id();
    const char *vol_name = mli_get_volume_name();

    if (!client || vol_id == 0) {
        rpc_resp_buffer[0] = 0x46;
        rpc_resp_buffer[1] = 0x01;
        rpc_resp_buffer[2] = 0x01;
        return 3;
    }
    if (!vol_name || vol_name[0] == '\0') {
        rpc_resp_buffer[0] = 0x46;
        rpc_resp_buffer[1] = 0x01;
        rpc_resp_buffer[2] = 0x02;
        return 3;
    }
    if (req_len < 2) {
        rpc_resp_buffer[0] = 0x46;
        rpc_resp_buffer[1] = 0x01;
        rpc_resp_buffer[2] = 0x03;
        return 3;
    }

    (void)mli_ensure_afp_connected();
    uint16_t chunk_idx = (uint16_t)req_buf[0] | ((uint16_t)req_buf[1] << 8);
    uint32_t offset = (uint32_t)chunk_idx * 512U;

    if (chunk_idx == 0) {
        s_boot_prodos_size = 0;

        char path[PRODOS_MAX_PATH_LEN + 1];
        size_t vlen = strlen(vol_name);
        if (vlen + 8 >= sizeof(path)) {
            rpc_resp_buffer[0] = 0x46;
            rpc_resp_buffer[1] = 0x02;
            rpc_resp_buffer[2] = (uint8_t)(vlen & 0xFFU);
            return 3;
        }
        path[0] = '/';
        memcpy(path + 1, vol_name, vlen);
        memcpy(path + 1 + vlen, "/PRODOS", 8);

        mli_afp_resolved_t res;
        char eff[PRODOS_MAX_PATH_LEN + 1];
        uint8_t resolve_err = mli_resolve_afp_target(path, false, eff, sizeof(eff), &res);
        if (resolve_err != 0x00) {
            rpc_resp_buffer[0] = 0x46;
            rpc_resp_buffer[1] = 0x03;
            rpc_resp_buffer[2] = resolve_err;
            return 3;
        }
        if (!res.has_entry || res.is_directory ||
            res.file_size == 0 || res.file_size > BOOT_PRODOS_BUF_MAX) {
            uint8_t detail = 0x01;
            if (res.has_entry && res.is_directory) {
                detail = 0x02;
            } else if (res.has_entry && res.file_size == 0) {
                detail = 0x03;
            } else if (res.has_entry && res.file_size > BOOT_PRODOS_BUF_MAX) {
                detail = 0x04;
            }
            rpc_resp_buffer[0] = 0x46;
            rpc_resp_buffer[1] = 0x04;
            rpc_resp_buffer[2] = detail;
            return 3;
        }

        uint16_t ref = 0;
        if (!afp_open_fork_did(client, vol_id, res.parent_dir_id, res.real_name,
                               &ref, AFP_TCP_TIMEOUT_MS)) {
            rpc_resp_buffer[0] = 0x46;
            rpc_resp_buffer[1] = 0x05;
            rpc_resp_buffer[2] = boot_afp_detail_code(client);
            return 3;
        }

        uint32_t total = 0;
        while (total < res.file_size) {
            uint32_t req = res.file_size - total;
            if (req > 2048U) {
                req = 2048U;
            }
            size_t got = 0;
            if (!afp_read(client, ref, total, req,
                          &s_boot_prodos_buf[total], &got, AFP_TCP_TIMEOUT_MS) ||
                got == 0) {
                uint8_t stage = (total == 0) ? 0x06 : 0x07;
                uint8_t detail = boot_afp_detail_code(client);
                afp_close_fork(client, ref, AFP_TCP_TIMEOUT_MS);
                rpc_resp_buffer[0] = 0x27;
                rpc_resp_buffer[1] = stage;
                rpc_resp_buffer[2] = detail;
                return 3;
            }
            total += (uint32_t)got;
        }
        afp_close_fork(client, ref, AFP_TCP_TIMEOUT_MS);

        s_boot_prodos_size = total;
    }

    if (s_boot_prodos_size == 0) {
        rpc_resp_buffer[0] = 0x46;
        rpc_resp_buffer[1] = 0x08;
        rpc_resp_buffer[2] = 0x00;
        return 3;
    }

    if (offset >= s_boot_prodos_size) {
        /* EOF chunk: status=0x00, len=0 (3 bytes) */
        rpc_resp_buffer[0] = 0x00;
        rpc_resp_buffer[1] = 0;
        rpc_resp_buffer[2] = 0;
        return 3;
    }

    uint32_t remain = s_boot_prodos_size - offset;
    uint16_t chunk_len = (remain > 512U) ? 512U : (uint16_t)remain;
    memcpy((void *)&rpc_resp_buffer[3], &s_boot_prodos_buf[offset], chunk_len);

    rpc_resp_buffer[0] = 0x00;
    rpc_resp_buffer[1] = (uint8_t)(chunk_len & 0xFFU);
    rpc_resp_buffer[2] = (uint8_t)((chunk_len >> 8) & 0xFFU);
    return (uint16_t)(3 + chunk_len);
}

#ifndef A2PICO_HOST_TEST

uint16_t mli_core_boot_handle_mount(void) {
    if (!afp_boot_connect_and_mount()) {
        rpc_resp_buffer[0] = 0x27;
        rpc_resp_buffer[1] = 0x01;
        rpc_resp_buffer[2] = 0x27;
        return 3;
    }

    const char *vol_name = mli_get_volume_name();
    size_t vlen = (vol_name != NULL) ? strlen(vol_name) : 0;
    if (vlen == 0 || vlen > 15) {
        rpc_resp_buffer[0] = 0x27;
        rpc_resp_buffer[1] = 0x02;
        rpc_resp_buffer[2] = (uint8_t)(vlen & 0xFFU);
        return 3;
    }

    const config_ui_session_params_t *session = config_ui_get_session_params();
    boot_startup_target_t target;
    uint8_t st = boot_resolve_startup_target(vol_name, session, &target);
    if (st != BOOT_MOUNT_STATUS_OK) {
        afp_session_mgr_reset();
        mli_set_afp_client(NULL, 0);
        mli_set_volume_name("");
        mli_core_set_mounted_volumes(NULL, NULL, 0);
        config_ui_reset_for_retry();
        rpc_resp_buffer[0] = BOOT_MOUNT_STATUS_ATINIT_ERR;
        rpc_resp_buffer[1] = 0x00;
        rpc_resp_buffer[2] = 0x00;
        return 3;
    }

    size_t pfx_len = strlen(target.prefix_path);
    size_t sys_len = strlen(target.startup_path);
    if (pfx_len == 0 || pfx_len > 64 || sys_len == 0 || sys_len > 70) {
        rpc_resp_buffer[0] = BOOT_MOUNT_STATUS_ATINIT_ERR;
        rpc_resp_buffer[1] = 0x01;
        rpc_resp_buffer[2] = 0x00;
        return 3;
    }

    uint16_t pos = 0;
    rpc_resp_buffer[pos++] = 0x00;
    rpc_resp_buffer[pos++] = (uint8_t)pfx_len;
    memcpy((void *)&rpc_resp_buffer[pos], target.prefix_path, pfx_len);
    pos += (uint16_t)pfx_len;
    rpc_resp_buffer[pos++] = (uint8_t)sys_len;
    memcpy((void *)&rpc_resp_buffer[pos], target.startup_path, sys_len);
    pos += (uint16_t)sys_len;
    rpc_resp_buffer[pos++] = target.is_atinit ? 0x01U : 0x00U;
    return pos;
}
#endif

