/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

/**
 * @file dsi_afp.h
 * @brief DSI / AFP public API prototypes
 */

#ifndef DSI_AFP_H
#define DSI_AFP_H

#include "dsi_protocol.h"
#include "afp_transport.h"

#ifdef __cplusplus
extern "C" {
#endif

// =============================================================================
// API prototypes
// =============================================================================

/**
 * @brief Initialize AFP client context
 */
void afp_client_init(afp_client_t *client);

/**
 * @brief Establish TCP connection to target server
 */
bool afp_connect(afp_client_t *client, const char *server_ip_str, uint16_t port, uint32_t timeout_ms);

/**
 * @brief Disconnect TCP session and release resources
 */
void afp_disconnect(afp_client_t *client);

/**
 * @brief Send DSI packet and wait for response (synchronous helper)
 */
bool dsi_send_and_wait(afp_client_t *client, uint8_t dsi_cmd, const uint8_t *payload, size_t payload_len, uint32_t timeout_ms);

typedef afp_client_t dsi_client_t;

/**
 * @brief Send standard 16-byte DSI Tickle (Keep-Alive) packet over TCP
 * @param client AFP client instance
 * @return true on successful transmission, false otherwise
 */
bool dsi_send_tickle(afp_client_t *client);

/**
 * @brief Background polling to send DSI Tickle if idle for >= 15 seconds
 * @param client AFP client instance
 */
void dsi_tickle_poll(afp_client_t *client);

/**
 * @brief Execute DSIOpenSession
 */
bool dsi_open_session(afp_client_t *client, uint32_t timeout_ms);

/**
 * @brief Execute DSICloseSession
 */
bool dsi_close_session(afp_client_t *client, uint32_t timeout_ms);

/**
 * @brief Execute FPGetSrvrInfo (DSIGetStatus) and parse server information
 * Note: Must be called outside/before an active DSI session. Calling within an active session
 * causes a timeout on Netatalk.
 */
bool afp_get_srvr_info(afp_client_t *client, afp_server_info_t *info, uint32_t timeout_ms);

/**
 * @brief Parse raw FPGetSrvrInfo reply payload into afp_server_info_t
 */
bool afp_parse_srvr_info(const uint8_t *payload, uint32_t data_len, afp_server_info_t *info);

/**
 * @brief Record server-advertised UAM strings (case-insensitive match) into afp_client_t
 */
void afp_client_set_advertised_uams(afp_client_t *client, const afp_server_info_t *info);

/**
 * @brief Execute FPLogin (Guest: "No User Authent")
 */
bool afp_login_guest(afp_client_t *client, const char *version, uint32_t timeout_ms);

/**
 * @brief Execute FPLogin with "Cleartxt Passwrd" UAM (or fallback to Guest if credentials are empty)
 * @param client AFP client instance
 * @param version AFP version string (e.g. "AFP2.2")
 * @param username Username string (if NULL or empty, falls back to afp_login_guest)
 * @param password Cleartext password string (up to 8 characters in AFP 2.x Cleartxt Passwrd)
 * @param timeout_ms Timeout in milliseconds
 * @return 0 (AFP_OK) on success, or negative AFP error code (e.g. kAFP_BadUAM, kAFP_UserNotAuth) on failure
 */
int32_t afp_login_cleartxt(afp_client_t *client, const char *version,
                           const char *username, const char *password,
                           uint32_t timeout_ms);

/**
 * @brief Execute FPLogout (Command 0x14)
 */
bool afp_logout(afp_client_t *client, uint32_t timeout_ms);

/**
 * @brief Execute FPGetSrvrParms (Command 0x10) to retrieve volume list and server time
 * @param client AFP client instance
 * @param parms Pointer to server parameters structure to populate
 * @param timeout_ms Timeout in milliseconds
 * @return true on success, false on failure (error in client->rx_dsi_error)
 */
bool afp_get_srvr_parms(afp_client_t *client, afp_srvr_parms_t *parms, uint32_t timeout_ms);

/**
 * @brief Execute FPOpenVol and get Volume ID
 */
bool afp_open_vol(afp_client_t *client, const char *vol_name, uint16_t *vol_id, uint32_t timeout_ms);

/**
 * @brief Execute FPOpenVol with optional volume password and get Volume ID
 */
bool afp_open_vol_with_password(afp_client_t *client, const char *vol_name,
                                const char *password, uint16_t *vol_id,
                                uint32_t timeout_ms);

/**
 * @brief Send a raw AFP login/login-continue command buffer and capture reply bytes
 */
bool afp_raw_login_command(afp_client_t *client, const uint8_t *cmd_buf,
                           uint16_t cmd_len, uint8_t *reply_buf,
                           uint16_t max_reply, uint16_t *out_reply_len,
                           int32_t *out_afp_err, uint32_t timeout_ms);

/**
 * @brief Execute FPGetVolParms (Command 0x11) to retrieve volume free/total bytes
 * @param client AFP client instance
 * @param vol_id Volume ID
 * @param bitmap Volume parameter bitmap (e.g. AFP_VOLBIT_BFREE | AFP_VOLBIT_BTOTAL)
 * @param out_bytes_free Optional pointer to receive 32-bit BytesFree (when AFP_VOLBIT_BFREE requested)
 * @param out_bytes_total Optional pointer to receive 32-bit BytesTotal (when AFP_VOLBIT_BTOTAL requested)
 * @param timeout_ms Timeout in milliseconds
 * @return true on success, false on failure (error in client->rx_dsi_error)
 */
bool afp_get_vol_parms(afp_client_t *client, uint16_t vol_id, uint16_t bitmap,
                       uint32_t *out_bytes_free, uint32_t *out_bytes_total,
                       uint32_t timeout_ms);

/**
 * @brief Execute FPOpenFork (Data Fork) and get OForkRefNum (Root directory)
 */
bool afp_open_fork(afp_client_t *client, uint16_t vol_id, const char *path, uint16_t *ofrefnum, uint32_t timeout_ms);

/**
 * @brief Execute FPOpenFork (Data or Resource Fork) with Directory ID, fork type, and access mode
 */
bool afp_open_fork_ex(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                      const char *path, uint8_t fork_type, uint16_t access_mode,
                      uint16_t *ofrefnum, uint32_t timeout_ms);

/**
 * @brief Execute FPOpenFork (Data Fork) with specified Directory ID and access mode
 */
bool afp_open_fork_did_mode(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                            const char *path, uint16_t access_mode, uint16_t *ofrefnum,
                            uint32_t timeout_ms);

/**
 * @brief Execute FPByteRangeLock (Command 0x01) on an open fork
 */
bool afp_byte_range_lock(afp_client_t *client, uint16_t ofork_ref,
                         uint8_t flags, uint32_t offset, uint32_t length,
                         uint32_t *out_range_start, uint32_t timeout_ms);

/**
 * @brief Retrieve cached server time (AFP 32-bit seconds) and capture timestamp (ms since boot)
 */
bool afp_get_cached_server_time(uint32_t *out_afp_sec, uint32_t *out_captured_ms);

/**
 * @brief Execute FPOpenFork (Data Fork) with specified Directory ID and get OForkRefNum
 */
bool afp_open_fork_did(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                       const char *path, uint16_t *ofrefnum, uint32_t timeout_ms);

/**
 * @brief Retrieve 32-bit Directory ID for a named subdirectory using FPGetFileDirParms (0x22)
 * @param client AFP client instance
 * @param vol_id Volume ID
 * @param parent_dir_id Parent Directory ID (e.g. AFP_DIRDID_ROOT = 2)
 * @param dir_name Name of subdirectory
 * @param out_dir_id Pointer to receive the resolved 32-bit Directory ID
 * @param timeout_ms Timeout in milliseconds
 * @return true on success, false on failure (error code in client->rx_dsi_error)
 */
bool afp_get_dir_id(afp_client_t *client, uint16_t vol_id, uint32_t parent_dir_id,
                    const char *dir_name, uint32_t *out_dir_id, uint32_t timeout_ms);

/**
 * @brief Retrieve file or directory metadata using FPGetFileDirParms (0x22)
 * @param client AFP client instance
 * @param vol_id Volume ID
 * @param dir_id Parent Directory ID (or target DirID if name is NULL/empty)
 * @param name Target file/dir name (relative to dir_id), or NULL/"" for dir_id itself
 * @param out_entry Pointer to afp_file_entry_t to populate
 * @param timeout_ms Timeout in milliseconds
 * @return true on success, false on failure (error code in client->rx_dsi_error)
 */
bool afp_get_file_dir_parms(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                            const char *name, afp_file_entry_t *out_entry, uint32_t timeout_ms);

/**
 * @brief Check whether a file has a non-zero resource fork (rsrc_fork_len > 0)
 */
bool afp_check_file_has_rsrc_fork(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                                  const char *path, uint32_t timeout_ms);

/**
 * @brief Resolve a ProDOS pathname (/VOL/SUB1/SUB2/LEAF) to parent DirID and leaf name
 */
bool afp_resolve_path(afp_client_t *client, uint16_t vol_id, const char *vol_name,
                      const char *prodos_path, uint32_t *out_parent_dir_id,
                      char *out_leaf_name, size_t leaf_max,
                      bool *out_is_vol_root, bool *out_parent_missing,
                      uint32_t timeout_ms);

/**
 * @brief Execute FPRead (read requested bytes from specified offset)
 */
bool afp_read(afp_client_t *client, uint16_t ofrefnum, uint32_t offset, uint32_t req_count, uint8_t *out_buf, size_t *actual_len, uint32_t timeout_ms);

/**
 * @brief Execute FPCloseFork (close open fork reference)
 */
bool afp_close_fork(afp_client_t *client, uint16_t ofrefnum, uint32_t timeout_ms);

/**
 * @brief Execute FPCloseVol (close mounted volume)
 */
bool afp_close_vol(afp_client_t *client, uint16_t vol_id, uint32_t timeout_ms);

/**
 * @brief Enumerate directory contents using FPEnumerate
 * @param client AFP client instance
 * @param vol_id Volume ID
 * @param dir_id Directory ID (AFP_DIRDID_ROOT = 2 for volume root)
 * @param start_index 1-based start index (usually 1)
 * @param max_entries Maximum entries to request (e.g. 30)
 * @param listing Pointer to listing structure to populate
 * @param timeout_ms Timeout in milliseconds
 * @return true on success, false on failure
 */
bool afp_enumerate(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                   uint16_t start_index, uint16_t max_entries,
                   afp_dir_listing_t *listing, uint32_t timeout_ms);

/**
 * @brief Create regular file on server volume and set ProDOS attributes
 * @param client AFP client instance
 * @param vol_id Volume ID
 * @param dir_id Directory ID (e.g. AFP_DIRDID_ROOT = 2)
 * @param path Target filename
 * @param file_type ProDOS file type (e.g. $04 for TXT, $06 for BIN)
 * @param aux_type ProDOS aux type (e.g. load address)
 * @param timeout_ms Timeout in milliseconds
 * @return true on success, false on failure (error code in client->rx_dsi_error)
 */
bool afp_create_file(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                     const char *path, uint8_t file_type, uint16_t aux_type,
                     uint32_t timeout_ms);

/**
 * @brief Write data payload to open fork
 * @param client AFP client instance
 * @param ofork_ref Open fork reference number
 * @param offset Byte offset in file
 * @param data Pointer to data to write
 * @param len Number of bytes to write (e.g. 512)
 * @param actual_written Output pointer for actual bytes written
 * @param timeout_ms Timeout in milliseconds
 * @return true on success, false on failure (error code in client->rx_dsi_error)
 */
bool afp_write_fork(afp_client_t *client, uint16_t ofork_ref, uint32_t offset,
                    const uint8_t *data, size_t len, size_t *actual_written,
                    uint32_t timeout_ms);

/**
 * @brief Flush open fork buffers to physical storage
 * @param client AFP client instance
 * @param ofork_ref Open fork reference number
 * @param timeout_ms Timeout in milliseconds
 * @return true on success, false on failure (error code in client->rx_dsi_error)
 */
bool afp_flush_fork(afp_client_t *client, uint16_t ofork_ref, uint32_t timeout_ms);

/**
 * @brief Delete a file or directory on server volume using FPDelete (0x08)
 * @param client AFP client instance
 * @param vol_id Volume ID
 * @param dir_id Directory ID (e.g. AFP_DIRDID_ROOT = 2)
 * @param path Target filename or path
 * @param timeout_ms Timeout in milliseconds
 * @return true on success, false on failure (error code in client->rx_dsi_error)
 */
bool afp_delete(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                const char *path, uint32_t timeout_ms);

/**
 * @brief Rename a file or directory on server volume using FPRename (0x1C)
 * @param client AFP client instance
 * @param vol_id Volume ID
 * @param src_dir_id Source directory ID
 * @param src_path Source filename
 * @param dst_dir_id Destination directory ID
 * @param dst_path Destination filename
 * @param timeout_ms Timeout in milliseconds
 * @return true on success, false on failure (error code in client->rx_dsi_error)
 */
bool afp_rename(afp_client_t *client, uint16_t vol_id,
                uint32_t src_dir_id, const char *src_path,
                uint32_t dst_dir_id, const char *dst_path,
                uint32_t timeout_ms);

/**
 * @brief Move and/or rename a file or directory across directories using FPMoveAndRename (0x17)
 */
bool afp_move_and_rename(afp_client_t *client, uint16_t vol_id,
                         uint32_t src_dir_id, const char *src_path,
                         uint32_t dst_dir_id, const char *new_name,
                         uint32_t timeout_ms);

/**
 * @brief Create a subdirectory on server volume using FPCreateDir (0x06)
 * @param client AFP client instance
 * @param vol_id Volume ID
 * @param dir_id Directory ID (e.g. AFP_DIRDID_ROOT = 2)
 * @param path Directory name or relative path
 * @param new_dir_id Pointer to receive new Directory ID (can be NULL)
 * @param timeout_ms Timeout in milliseconds
 * @return true on success, false on failure (error code in client->rx_dsi_error)
 */
bool afp_create_dir(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                    const char *path, uint32_t *new_dir_id, uint32_t timeout_ms);

/**
 * @brief Modify file access attributes using FPSetFileParms (0x1E)
 * @param client AFP client instance
 * @param vol_id Volume ID
 * @param dir_id Directory ID
 * @param path Target filename
 * @param access_byte ProDOS access byte (e.g. $01 for Read-Only, $C3 for Full Access)
 * @param timeout_ms Timeout in milliseconds
 * @return true on success, false on failure (error code in client->rx_dsi_error)
 */
bool afp_set_file_access(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                         const char *path, uint8_t access_byte, uint32_t timeout_ms);

/**
 * @brief Modify file attributes and timestamps using FPSetFileParms (0x1E)
 * @param client AFP client instance
 * @param vol_id Volume ID
 * @param dir_id Directory ID
 * @param path Target filename
 * @param access_byte ProDOS access byte ($80 Destroy, $40 Rename, $02 Write)
 * @param create_time_afp AFP epoch creation timestamp (0 to leave unchanged)
 * @param mod_time_afp AFP epoch modification timestamp (0 to leave unchanged)
 * @param timeout_ms Timeout in milliseconds
 * @return true on success, false on failure (error code in client->rx_dsi_error)
 */
bool afp_set_file_parms(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                        const char *path, uint8_t access_byte,
                        uint32_t create_time_afp, uint32_t mod_time_afp,
                        uint32_t timeout_ms);

/**
 * @brief Modify file Attributes, FinderInfo (ProDOS type/aux), and ModDate using FPSetFileParms (0x1E)
 */
bool afp_set_file_info_full(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                            const char *path, uint8_t access_byte,
                            uint8_t file_type, uint16_t aux_type,
                            int32_t mod_time_afp, bool has_mod_time,
                            uint32_t timeout_ms);

/**
 * @brief Modify directory Attributes and ModDate using FPSetDirParms (0x1D)
 */
bool afp_set_dir_parms(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                       const char *path, uint8_t access_byte,
                       int32_t mod_time_afp, bool has_mod_time,
                       uint32_t timeout_ms);

/**
 * @brief Map a numeric AFP User or Group ID to its name using FPMapID (0x15)
 */
bool afp_map_id(afp_client_t *client, uint8_t subfunc, uint32_t id,
                char *out_name, size_t max_len, uint32_t timeout_ms);

/**
 * @brief Map an AFP User or Group name to its numeric ID using FPMapName (0x16)
 */
bool afp_map_name(afp_client_t *client, uint8_t subfunc, const char *name,
                  uint32_t *out_id, uint32_t timeout_ms);

/**
 * @brief Get directory OwnerID, GroupID, and AccessRights using FPGetFileDirParms (0x22)
 */
bool afp_get_dir_access(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                        const char *path, uint32_t *out_owner_id,
                        uint32_t *out_group_id, uint32_t *out_access_rights,
                        uint32_t timeout_ms);

/**
 * @brief Set directory OwnerID, GroupID, and/or AccessRights using FPSetFileDirParms (0x23)
 */
bool afp_set_dir_access(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                        const char *path, uint16_t dir_bitmap,
                        uint32_t owner_id, uint32_t group_id,
                        uint32_t access_rights, uint32_t timeout_ms);

/**
 * @brief Get logical fork length (EOF) using FPGetForkParms (0x0E)
 * @param client AFP client instance
 * @param ofork_ref Open fork reference number
 * @param out_len Pointer to receive logical fork length
 * @param timeout_ms Timeout in milliseconds
 * @return true on success, false on failure (error code in client->rx_dsi_error)
 */
bool afp_get_fork_len(afp_client_t *client, uint16_t ofork_ref,
                      uint32_t *out_len, uint32_t timeout_ms);

/**
 * @brief Set logical fork length (EOF) using FPSetForkParms (0x1F)
 * @param client AFP client instance
 * @param ofork_ref Open fork reference number
 * @param new_len New logical fork length in bytes
 * @param timeout_ms Timeout in milliseconds
 * @return true on success, false on failure (error code in client->rx_dsi_error)
 */
bool afp_set_fork_len(afp_client_t *client, uint16_t ofork_ref,
                      uint32_t new_len, uint32_t timeout_ms);

/**
 * @brief Print binary data in hexdump format
 */
void afp_hexdump(const void *data, size_t size);

#ifdef __cplusplus
}
#endif

#endif // DSI_AFP_H
