/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#ifndef A2PICO_HOST_TEST
#include "hardware/structs/sio.h"
extern const uint8_t bootstrap_bin[];
extern const uint8_t bootstrap_bin_end[];
#endif
#include "board.h"
#include "config_ui.h"
#include "dataport.h"
#include "dsi_afp.h"
#include "mli_core.h"
#include "mli_dispatch.h"
#include "mli_internal.h"
#include "mli_rpc_defs.h"
#include "unit_alloc.h"
#include "volume_match.h"

static inline void __dmb(void) { __asm__ volatile("" ::: "memory"); }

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
__attribute__((weak)) uint8_t config_ui_process(uint8_t key, uint8_t *screen_buffer_960) {
  (void)key;
  (void)screen_buffer_960;
  return 0;
}

static const uint8_t s_core_param_sizes[18] = {
    12, /* $C0 CREATE */
    3,  /* $C1 DESTROY */
    5,  /* $C2 RENAME */
    12, /* $C3 SET_FILE_INFO */
    18, /* $C4 GET_FILE_INFO */
    4,  /* $C5 ON_LINE */
    3,  /* $C6 SET_PREFIX */
    3,  /* $C7 GET_PREFIX */
    6,  /* $C8 OPEN */
    4,  /* $C9 NEWLINE */
    8,  /* $CA READ */
    8,  /* $CB WRITE */
    2,  /* $CC CLOSE */
    2,  /* $CD FLUSH */
    5,  /* $CE SET_MARK */
    5,  /* $CF GET_MARK */
    5,  /* $D0 SET_EOF */
    5   /* $D1 GET_EOF */
};

static bool is_core_path_call(uint8_t call_id) {
  return (call_id >= 0xC0 && call_id <= 0xC4) || call_id == 0xC6 ||
         call_id == 0xC8 || call_id == 0x43;
}

#ifndef A2PICO_HOST_TEST
static inline bool mli_sio_fifo_has_data(void) {
  return (sio_hw->fifo_st & SIO_FIFO_ST_VLD_BITS) != 0;
}
static inline uint32_t mli_sio_fifo_pop(void) { return sio_hw->fifo_rd; }
static inline void mli_sio_fifo_push(uint32_t val) { sio_hw->fifo_wr = val; }
#else
bool mli_sio_fifo_has_data(void);
uint32_t mli_sio_fifo_pop(void);
void mli_sio_fifo_push(uint32_t val);
#endif

void mli_core_process_fifo(void) {
  if (g_hw_reset_pending) {
    mli_core_perform_hw_reset();
  }
  while (mli_sio_fifo_has_data()) {
    uint32_t raw = mli_sio_fifo_pop();

    if (raw == SIO_EVT_RPC_TRIGGER) {
      uint8_t status;
      if (g_mli_rpc_ctx.call_id == MLI_CMD_GET_PREFIX) {
        status = mli_is_prefix_active() ? STATUS_OK : STATUS_BYPASS;
      } else if (g_mli_rpc_ctx.call_id == MLI_CMD_SET_PREFIX) {
        if (g_mli_rpc_ctx.path_len == 0 ||
            (g_mli_rpc_ctx.path_len == 1 &&
             (g_mli_rpc_ctx.path_buf[0] & 0x7Fu) == '/')) {
          mli_set_prefix_str("");
          mli_set_prefix_sync_state(true, 0x00, false, 0x00);
          status = STATUS_BYPASS;
        } else {
          volume_match_result_t pmatch =
              (volume_match_get_count() > 0)
                  ? volume_match_evaluate(&g_mli_rpc_ctx, 0, false)
                  : volume_match_request(
                        &g_mli_rpc_ctx,
                        (mli_get_volume_name() &&
                         mli_get_volume_name()[0] != '\0')
                            ? mli_get_volume_name()
                            : "A2FILES",
                        (mli_get_unit_num() != 0)
                            ? mli_get_unit_num()
                            : (uint8_t)((board_slot() & 0x07) << 4),
                        0, false);
          if (pmatch == VOL_MATCH_BYPASS) {
            mli_set_prefix_str("");
            mli_set_prefix_sync_state(false, 0x00, false, 0x00);
            status = STATUS_BYPASS;
          } else {
            status = mli_dispatch_eval_call(g_mli_rpc_ctx.call_id);
          }
        }
      } else {
        uint8_t param_unit = 0;
        bool is_active_ref = false;
        volume_match_result_t match_res;

        if (volume_match_get_count() > 0) {
          match_res =
              volume_match_evaluate(&g_mli_rpc_ctx, param_unit, is_active_ref);
        } else {
          const char *vol_name = mli_get_volume_name();
          if (vol_name == NULL || vol_name[0] == '\0') {
            vol_name = "A2FILES";
          }
          uint8_t active_unit = mli_get_unit_num();
          if (active_unit == 0) {
            active_unit = (uint8_t)((board_slot() & 0x07) << 4);
          }

          match_res = volume_match_request(
              &g_mli_rpc_ctx, vol_name, active_unit, param_unit, is_active_ref);
        }

        if (match_res == VOL_MATCH_BYPASS) {
          status = STATUS_BYPASS; /* $40 */
        } else {
          status = mli_dispatch_eval_call(g_mli_rpc_ctx.call_id);
        }
      }

      g_mli_rpc_ctx.status = status;
      __dmb();

      /* Send response event back to Core 1 */
      mli_sio_fifo_push(SIO_EVT_RPC_RESP_BASE | (uint32_t)(status & 0xFF));
      continue;
    }

    uint8_t offset = (uint8_t)((raw >> 8) & 0xFF);
    uint8_t data = (uint8_t)(raw & 0xFF);

    if (offset == 0xEE && data == 0x41) {
      /* Priority routing: SET_PREFIX ($C6) and GET_PREFIX ($C7) always enter
       * Core 0 prefix handler before volume_match */
      if (rpc_req_len >= 2 && (rpc_req_buffer[0] == MLI_CMD_SET_PREFIX ||
                               rpc_req_buffer[0] == MLI_CMD_GET_PREFIX)) {
        uint8_t call_id = rpc_req_buffer[0];
        uint8_t psize = s_core_param_sizes[call_id - 0xC0];
        if (rpc_req_len < (uint16_t)(1 + psize)) {
          rpc_resp_buffer[0] = MLI_ERR_BAD_PARAM_CNT;
          rpc_resp_len = 1;
        } else {
          bool bypass = false;
          uint16_t min_resp = (uint16_t)(1 + psize + 2);
          uint16_t out_len = 0;
          uint8_t err;
          if (call_id == MLI_CMD_SET_PREFIX) {
            err = mli_prefix_rpc_set(
                (const uint8_t *)&rpc_req_buffer[1 + psize],
                (uint16_t)(rpc_req_len - (1 + psize)), &bypass);
          } else {
            err = mli_prefix_rpc_get((uint8_t *)&rpc_resp_buffer[min_resp],
                                     (uint16_t)(RPC_BUFFER_SIZE - min_resp),
                                     &out_len, &bypass);
          }

          if (bypass) {
            uint8_t sync_flags = 0;
            mli_prefix_sync_t sync = {false, 0, false, 0};
            if (call_id == MLI_CMD_SET_PREFIX) {
              mli_get_prefix_sync(&sync);
              if (sync.pfixptr_valid) {
                sync_flags |= SYNC_FLAG_PFIXPTR;
              }
              if (sync.devnum_valid) {
                sync_flags |= SYNC_FLAG_DEVNUM;
              }
            }
            if (sync_flags != 0) {
              rpc_resp_buffer[0] =
                  (uint8_t)(STATUS_GLOBAL_SYNC | STATUS_BYPASS);
              rpc_resp_buffer[1] = sync_flags;
              rpc_resp_buffer[2] = sync.pfixptr_val;
              rpc_resp_buffer[3] = sync.devnum_val;
              rpc_resp_len = 4;
            } else {
              rpc_resp_buffer[0] = STATUS_BYPASS; /* $40 */
              rpc_resp_len = 1;
            }
          } else {
            uint8_t sync_flags = 0;
            mli_prefix_sync_t sync = {false, 0, false, 0};
            if (call_id == MLI_CMD_SET_PREFIX && err == MLI_ERR_OK) {
              mli_get_prefix_sync(&sync);
              if (sync.pfixptr_valid) {
                sync_flags |= SYNC_FLAG_PFIXPTR;
              }
              if (sync.devnum_valid) {
                sync_flags |= SYNC_FLAG_DEVNUM;
              }
            }
            uint16_t sync_hdr_len = (sync_flags != 0) ? 3u : 0u;
            if (sync_flags != 0) {
              rpc_resp_buffer[0] =
                  (uint8_t)(STATUS_GLOBAL_SYNC | (err & 0x7Fu));
              rpc_resp_buffer[1] = sync_flags;
              rpc_resp_buffer[2] = sync.pfixptr_val;
              rpc_resp_buffer[3] = sync.devnum_val;
            } else {
              rpc_resp_buffer[0] = err;
            }
            memcpy((void *)&rpc_resp_buffer[1u + sync_hdr_len],
                   (const void *)&rpc_req_buffer[1], psize);
            if (err != MLI_ERR_OK) {
              out_len = 0;
            }
            rpc_resp_buffer[1u + sync_hdr_len + psize] =
                (uint8_t)(out_len & 0xFF);
            rpc_resp_buffer[2u + sync_hdr_len + psize] =
                (uint8_t)((out_len >> 8) & 0xFF);
            rpc_resp_len = (uint16_t)(min_resp + sync_hdr_len + out_len);
          }
        }
        __dmb();
        g_board_status = BOARD_STATUS_DONE; /* Done */
        continue;
      }

      /* Default to BYPASS for short (< 2B) or out-of-range (< $C0 / > $D1)
       * calls such as QUIT ($65) */
      volume_match_result_t match_res = VOL_MATCH_BYPASS;

      if (rpc_req_len >= 1 && rpc_req_buffer[0] == 0x65) {
        /* ProDOS QUIT ($65): close all AFP open files before bypassing to host */
        mli_file_close_all();
      } else if (rpc_req_len >= 2) {
        uint8_t call_id = rpc_req_buffer[0];
        if (call_id == 0x42 || call_id == 0x82) {
          if (volume_match_get_count() > 0 || mli_get_volume_name()[0] != '\0' ||
              mli_get_afp_client() != NULL) {
            match_res = VOL_MATCH_HIT;
          }
        } else if (call_id == 0x43 || call_id == 0x44 ||
                   (call_id >= 0xC0 && call_id <= 0xD1)) {
          uint8_t psize = (call_id == 0x43)
                              ? 7u
                              : ((call_id == 0x44)
                                     ? 12u
                                     : s_core_param_sizes[call_id - 0xC0]);
          mli_rpc_context_t ctx;
          memset(&ctx, 0, sizeof(ctx));
          ctx.call_id = call_id;

          uint8_t param_unit =
              (call_id == 0xC5 && rpc_req_len >= 3) ? rpc_req_buffer[2] : 0;
          bool is_active_ref =
              ((call_id == 0x44 || (call_id >= 0xC9 && call_id <= 0xD1)) &&
               rpc_req_len >= 3)
                  ? (mli_file_get_entry(rpc_req_buffer[2]) != NULL)
                  : false;

          if (call_id == 0xCC && rpc_req_len >= 3 &&
              rpc_req_buffer[2] == 0x00) {
            /* ProDOS CLOSE(0): close all AFP open files, then bypass to host
             * ProDOS */
            mli_file_close_all();
          } else if (call_id == 0xCD && rpc_req_len >= 3 &&
                     rpc_req_buffer[2] == 0x00) {
            /* ProDOS FLUSH(0): flush all AFP open files; return error on failure
             * or bypass to host ProDOS on success */
            (void)mli_ensure_afp_connected();
            uint8_t ferr = mli_file_flush_all();
            if (ferr != MLI_ERR_OK) {
              rpc_resp_buffer[0] = ferr;
              memcpy((void *)&rpc_resp_buffer[1],
                     (const void *)&rpc_req_buffer[1], psize);
              rpc_resp_buffer[1 + psize] = 0x00;
              rpc_resp_buffer[2 + psize] = 0x00;
              rpc_resp_len = (uint16_t)(1 + psize + 2);
              __dmb();
              g_board_status = BOARD_STATUS_DONE; /* Done */
              continue;
            }
          }

          if (is_core_path_call(call_id) &&
              rpc_req_len > (uint16_t)(1 + psize)) {
            uint8_t plen = rpc_req_buffer[1 + psize];
            uint16_t avail = (uint16_t)(rpc_req_len - (2 + psize));
            uint8_t copy_len = plen;
            if (copy_len > avail) {
              copy_len = (uint8_t)avail;
            }
            if (copy_len > PATH_BUF_SIZE) {
              copy_len = PATH_BUF_SIZE;
            }
            ctx.path_len = copy_len;
            if (copy_len > 0) {
              memcpy(ctx.path_buf, (const void *)&rpc_req_buffer[2 + psize],
                     copy_len);
            }
            ctx.path_buf[copy_len] = '\0';
          }

          if (volume_match_get_count() > 0) {
            match_res = volume_match_evaluate(&ctx, param_unit, is_active_ref);
          } else {
            const char *vol_name = mli_get_volume_name();
            if (vol_name == NULL || vol_name[0] == '\0') {
              vol_name = "A2FILES";
            }
            uint8_t active_unit = mli_get_unit_num();
            if (active_unit == 0) {
              active_unit = (uint8_t)((board_slot() & 0x07) << 4);
            }
            match_res = volume_match_request(&ctx, vol_name, active_unit,
                                             param_unit, is_active_ref);
          }
        }
      }

      if (match_res == VOL_MATCH_BYPASS) {
        rpc_resp_buffer[0] = STATUS_BYPASS; /* $40 */
        rpc_resp_len = 1;
        __dmb();
        g_board_status = BOARD_STATUS_DONE; /* Done */
      } else {
        /* Execute Through RPC dispatch on Core 0 */
        (void)mli_ensure_afp_connected();
        rpc_resp_len =
            mli_rpc_dispatch((const uint8_t *)rpc_req_buffer, rpc_req_len,
                             (uint8_t *)rpc_resp_buffer, RPC_BUFFER_SIZE);
        __dmb();
        g_board_status = BOARD_STATUS_DONE; /* Done */
      }
    } else if (offset == 0xEE && data == CMD_REGISTER_UNIT) {
      uint8_t units[MAX_PRODOS_DEVICES];
      uint8_t count = mli_core_handle_register_unit_multi(
          (const uint8_t *)rpc_req_buffer, rpc_req_len, units,
          MAX_PRODOS_DEVICES);

      rpc_resp_buffer[0] = count;
      for (uint8_t i = 0; i < count; i++) {
        rpc_resp_buffer[1 + i] = units[i];
      }
      rpc_resp_len = (uint16_t)(1 + count);
      __dmb();
      g_board_status = BOARD_STATUS_DONE; /* Done */
    } else if (offset == 0xEE && data == 0x80) {
#ifndef A2PICO_HOST_TEST
      mli_core_perform_hw_reset();
      /* CMD_BOOTSTRAP: 2-byte LE length + bootstrap_bin[] payload */
      const uint16_t bootstrap_len = (uint16_t)(bootstrap_bin_end - bootstrap_bin);
      rpc_resp_buffer[0] = (uint8_t)(bootstrap_len & 0xFF);
      rpc_resp_buffer[1] = (uint8_t)((bootstrap_len >> 8) & 0xFF);
      memcpy((void *)&rpc_resp_buffer[2], bootstrap_bin, bootstrap_len);
      rpc_resp_len = (uint16_t)(2 + bootstrap_len);
      __dmb();
      g_board_status = BOARD_STATUS_READY; /* Ready */
#endif
    } else if (offset == 0xEE && data == CMD_BOOT_PRODOS_CHUNK) {
      rpc_resp_len = mli_core_boot_prodos_chunk((const uint8_t *)rpc_req_buffer, rpc_req_len);
      __dmb();
      g_board_status = BOARD_STATUS_DONE; /* Done */
    } else if (offset == 0xEE && data == CMD_BOOT_MOUNT) {
#ifndef A2PICO_HOST_TEST
      rpc_resp_len = mli_core_boot_handle_mount();
      __dmb();
      g_board_status = BOARD_STATUS_DONE; /* Done */
#endif
    } else if (offset == 0xEE && data == CMD_BOOT_UI) {
      uint8_t key = (rpc_req_len >= 1) ? rpc_req_buffer[0] : 0x00;
      uint8_t ret = config_ui_process(key, (uint8_t *)&rpc_resp_buffer[1]);
      uint8_t mode = (uint8_t)(ret & CONFIG_RET_MODE_MASK);
      uint16_t cols = ((ret & CONFIG_RET_40COL_MASK) != 0) ? SCREEN_40_COLS
                                                           : SCREEN_COLS;
      rpc_resp_buffer[0] = ret;
      if (mode == CONFIG_RET_FULL_UPDATE) {
        rpc_resp_len = (uint16_t)(1U + (uint16_t)SCREEN_ROWS * cols);
      } else if (mode == CONFIG_RET_ROW_UPDATE) {
        uint8_t num_dirty = rpc_resp_buffer[1];
        if (num_dirty > SCREEN_ROWS) {
          num_dirty = SCREEN_ROWS;
        }
        rpc_resp_len = (uint16_t)(2U + (uint16_t)num_dirty * (1U + cols));
      } else {
        rpc_resp_len = 1;
      }
      __dmb();
      g_board_status = BOARD_STATUS_DONE; /* Done */
    }
  }
}
