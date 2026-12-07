/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

/**
 * @file dsi_afp.h
 * @brief DSI (Data Stream Interface) and AFP (Apple Filing Protocol) definitions and API
 */

#ifndef DSI_PROTOCOL_H
#define DSI_PROTOCOL_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#if __has_include(<lwip/ip_addr.h>)
#include "lwip/ip_addr.h"
#include "lwip/tcp.h"
#else
struct tcp_pcb;
typedef struct { uint32_t addr; } ip_addr_t;
#endif

#ifdef __cplusplus
extern "C" {
#endif

// =============================================================================
// DSI (Data Stream Interface) definitions
// =============================================================================

// Default TCP operation timeout in milliseconds
#ifndef AFP_TCP_TIMEOUT_MS
#define AFP_TCP_TIMEOUT_MS      10000
#endif

// DSI Flags
#define DSI_FLAG_REQUEST        0x00
#define DSI_FLAG_REPLY          0x01

// DSI Command Codes
#define DSI_CMD_CLOSE_SESSION   1   // Close session
#define DSI_CMD_COMMAND         2   // AFP command transmission
#define DSI_CMD_GET_STATUS      3   // Get server status (session not required)
#define DSI_CMD_OPEN_SESSION    4   // Open session
#define DSI_CMD_TICKLE          5   // Keep-alive tickle
#define DSI_CMD_WRITE           6   // Write
#define DSI_CMD_ATTENTION       8   // Attention notice

// DSI OpenSession Option Types
#define DSI_OPT_SERV_QUANTUM    0x00  // Server Request Quantum (4 bytes)
#define DSI_OPT_ATTN_QUANTUM    0x01  // Client Attention Quantum (4 bytes)
#define DSI_OPT_REPLAY_CACHE    0x02  // Replay Cache Size (AFP 3.3+)

/**
 * @brief 16-byte fixed DSI Header Structure
 * All multibyte fields are in network byte order (Big-Endian).
 */
typedef struct __attribute__((packed)) {
    uint8_t  flags;            // 0x00: Request, 0x01: Reply
    uint8_t  command;          // DSI_CMD_*
    uint16_t request_id;       // Sequence ID
    union {
        uint32_t error_code;   // Reply: AFP/DSI error code (0 = success)
        uint32_t write_offset; // Request (DSIWrite): write offset
    };
    uint32_t total_data_len;   // Payload length following header (bytes)
    uint32_t reserved;         // Reserved (0)
} dsi_header_t;

// =============================================================================
// AFP (Apple Filing Protocol) command code definitions
// =============================================================================
#define AFP_CMD_BYTE_LOCK       0x01
#define AFP_CMD_CLOSE_VOL       0x02
#define AFP_CMD_CLOSE_DIR       0x03
#define AFP_CMD_CLOSE_FORK      0x04
#define AFP_CMD_COPY_FILE       0x05
#define AFP_CMD_CREATE_DIR      0x06
#define AFP_CMD_CREATE_FILE     0x07
#define AFP_CMD_DELETE          0x08
#define AFP_CMD_ENUMERATE       0x09
#define AFP_CMD_FLUSH           0x0A
#define AFP_CMD_FLUSH_FORK      0x0B
#define AFP_CMD_GET_FORK_PARAMS 0x0E
#define AFP_CMD_GET_SRVR_INFO   0x0F  // Command $0F (15)
#define AFP_CMD_GET_SRVR_PARMS  0x10
#define AFP_CMD_GET_VOL_PARAMS  0x11
#define AFP_CMD_LOGIN           0x12  // Command $12 (18)
#define AFP_CMD_LOGIN_CONT      0x13  // Command $13 (19)
#define AFP_CMD_LOGOUT          0x14  // Command $14 (20)
#define AFP_CMD_MAP_ID          0x15
#define AFP_CMD_MAP_NAME        0x16
#define AFP_CMD_MOVE_RENAME     0x17
#define AFP_CMD_OPEN_VOL        0x18  // Command $18 (24) - Netatalk: afp_openvol
#define AFP_CMD_OPEN_DIR        0x19  // Command $19 (25)
#define AFP_CMD_OPEN_FORK       0x1A  // Command $1A (26) - Netatalk: afp_openfork
#define AFP_CMD_READ            0x1B  // Command $1B (27) - Netatalk: afp_read
#define AFP_CMD_RENAME          0x1C
#define AFP_CMD_SET_DIR_PARAMS  0x1D
#define AFP_CMD_SET_FIL_PARAMS  0x1E  // Command $1E (30) - Netatalk: afp_setfilparams
#define AFP_CMD_SET_FORK_PARAMS 0x1F  // Command $1F (31) - Netatalk: afp_setforkparams
#define AFP_CMD_WRITE           0x21  // Command $21 (33) - FPWrite (32-bit offset)
#define AFP_CMD_GET_FIL_DIR_PARAMS 0x22 // Command $22 (34) - Netatalk: afp_getfiledirparms
#define AFP_CMD_SET_FIL_DIR_PARAMS 0x23 // Command $23 (35) - Netatalk: afp_setfiledirparms
#define AFP_CMD_READ_EXT        0x30  // Command $30 (48) - Netatalk: afp_read_ext

// AFP Error Codes
#define AFP_OK                  0
#define AFPERR_MAXSESS          (-1068)
#define AFPERR_ACCESS           (-5000)
#define AFPERR_AUTHCONT         (-5001)
#define AFPERR_BADUAM           (-5002)
#define AFPERR_BADVERS          (-5003)
#define AFPERR_BITMAP           (-5004)
#define AFPERR_CANTMOVE         (-5005)
#define AFPERR_DENYCONF         (-5006)
#define AFPERR_DIRNEMPT         (-5007)
#define AFPERR_DFULL            (-5008)
#define AFPERR_EOF              (-5009)
#define AFPERR_BUSY             (-5010)
#define AFPERR_FILEEXIST        (-5011)
#define AFPERR_NOITEM           (-5012)
#define AFPERR_VOLFULL          (-5013)
#define AFPERR_MISC             (-5014)
#define AFPERR_EXIST            (-5017)
#define AFPERR_NOOBJ            (-5018)
#define AFPERR_PARAM            (-5019)
#define AFPERR_NOTAUTH          (-5023)
#define AFPERR_NOOP             (-5024)
#define AFPERR_BADTYPE          (-5025)
#define AFPERR_NFILE            (-5026)
#define AFPERR_SHUTDOWN         (-5027)
#define AFPERR_VLOCK            (-5031)
#define AFPERR_LOCKERR          (-5032)
#define AFPERR_NLOCK            (-5020)
#define AFPERR_RANGEOVR         (-5021)
#define AFPERR_PWDEXPR          (-5042)
#define AFPERR_PWDCHNG          (-5045)

// Standard Apple AFP Error Aliases (kAFP_*)
#define kAFP_NoErr              AFP_OK
#define kAFP_BadUAM             AFPERR_BADUAM
#define kAFP_BadVersNum         AFPERR_BADVERS
#define kAFP_MiscErr            AFPERR_MISC
#define kAFP_LockErr            AFPERR_LOCKERR
#define kAFP_ParamErr           AFPERR_PARAM
#define kAFP_UserNotAuth        AFPERR_NOTAUTH
#define kAFP_BadPassword        AFPERR_NOTAUTH
#define kAFP_PwdExpired         AFPERR_PWDEXPR
#define kAFP_PwdNeedsChange     AFPERR_PWDCHNG

// AFP UAM definitions
#define AFP_UAM_NO_USER_AUTHENT "No User Authent"
#define AFP_UAM_CLEARTEXT       "Cleartxt Passwrd"
#define AFP_UAM_CLEARTXT        AFP_UAM_CLEARTEXT
#define AFP_CLEARTXT_PASSWD_LEN 8

// Volume Parameter Bitmap Bits
#define AFP_VOLBIT_ATTR         (1 << 0)
#define AFP_VOLBIT_SIG          (1 << 1)
#define AFP_VOLBIT_CDATE        (1 << 2)
#define AFP_VOLBIT_MDATE        (1 << 3)
#define AFP_VOLBIT_BDATE        (1 << 4)
#define AFP_VOLBIT_VID          (1 << 5)  // 0x0020 (Volume ID)
#define AFP_VOLBIT_BFREE        (1 << 6)
#define AFP_VOLBIT_BTOTAL       (1 << 7)
#define AFP_VOLBIT_NAME         (1 << 8)
#define AFP_VOLBIT_BSIZE        (1 << 9)

// File / Directory Parameter Bitmap Bits
#define AFP_FBIT_ATTR           0x0001
#define AFP_FBIT_PARENT_DID     0x0002
#define AFP_FBIT_CREATE_DATE    0x0004
#define AFP_FBIT_MOD_DATE       0x0008
#define AFP_FBIT_FINDER_INFO    0x0020
#define AFP_FBIT_LONG_NAME      0x0040
#define AFP_FBIT_NODE_ID        0x0100
#define AFP_FBIT_DATA_FORK_LEN  0x0200
#define AFP_FBIT_RSRC_FORK_LEN  0x0400
#define AFP_FILBIT_RSRC_LEN     AFP_FBIT_RSRC_FORK_LEN
#define AFP_FBIT_PRODOS_INFO    0x2000

// Directory-specific Parameter Bitmap Bits (FPGetFileDirParms / FPSetFileDirParms)
#define AFP_DBIT_OWNER_ID       0x0200
#define AFP_DBIT_GROUP_ID       0x0400
#define AFP_DBIT_ACCESS_RIGHTS  0x0800

// FPMapID / FPMapName Subfunctions
#define AFP_MAP_ID_USER_TO_NAME   1
#define AFP_MAP_ID_GROUP_TO_NAME  2
#define AFP_MAP_NAME_USER_TO_ID   3
#define AFP_MAP_NAME_GROUP_TO_ID  4

// File / Directory Attributes & FinderInfo Flags
#define AFP_ATTR_INVISIBLE      0x0001
#define AFP_FINDER_FLAG_INVIS   0x4000

// Fork Type
#define AFP_FORK_DATA           0x00
#define AFP_FORK_RESOURCE       0x80

// Access Mode
#define AFP_ACCESS_READ         0x0001
#define AFP_ACCESS_WRITE        0x0002
#define AFP_ACCESS_DENY_READ    0x0010
#define AFP_ACCESS_DENY_WRITE   0x0020

// Path Type
#define AFP_PATHTYPE_SHORT      0x01
#define AFP_PATHTYPE_LONG       0x02
#define AFP_PATHTYPE_UTF8       0x03

// Directory ID Root
#define AFP_DIRDID_ROOT         2

// =============================================================================
// Client context and data structures
// =============================================================================
#define AFP_RX_BUF_SIZE         4160
#define AFP_TX_BUF_SIZE         1024

typedef enum {
    AFP_TRANSPORT_NONE = 0,
    AFP_TRANSPORT_DSI,
    AFP_TRANSPORT_ASP
} afp_transport_type_t;

typedef struct {
    uint16_t server_net;
    uint8_t server_node;
    uint8_t sls_sock;
    uint8_t sss_sock;
    uint8_t wss_sock;
    uint8_t session_id;
    uint16_t seq_num;
} afp_asp_conn_t;

typedef struct {
    afp_transport_type_t transport;

    struct tcp_pcb *pcb;
    ip_addr_t server_ip;
    uint16_t server_port;
    uint16_t next_request_id;

    afp_asp_conn_t asp;

    // Connection state
    volatile bool connected;
    volatile bool conn_failed;

    // Activity tracking for keep-alive tickle
    uint64_t last_activity_us;

    // TX/RX buffers
    uint8_t tx_buf[AFP_TX_BUF_SIZE];
    uint8_t rx_buf[AFP_RX_BUF_SIZE];
    volatile size_t rx_len;
    volatile bool rx_complete;
    volatile int32_t rx_dsi_error;

    // Session and mount state
    uint16_t volume_id;        // Deprecated: multi-volume table managed by Core 0
    uint16_t fork_ref_num;
    uint32_t server_quantum;
    char uam_cleartxt_name[32];
    char uam_guest_name[32];
} afp_client_t;

/**
 * @brief Volume descriptor entry returned by FPGetSrvrParms
 */
#define AFP_MAX_SRVR_VOLS 16
#define AFP_VOL_NAME_MAX  32

typedef struct {
    uint8_t flags;                 // Bit 0: HasConfigInfo, Bit 7: HasPassword
    char name[AFP_VOL_NAME_MAX];   // C-string (null-terminated)
} afp_volume_desc_t;

/**
 * @brief Server parameters structure populated by FPGetSrvrParms (Command 0x10)
 */
typedef struct {
    uint32_t server_time;          // Server time in seconds (Macintosh Epoch: Jan 1, 1904)
    uint8_t num_volumes;           // Number of volumes returned
    afp_volume_desc_t volumes[AFP_MAX_SRVR_VOLS];
} afp_srvr_parms_t;

/**
 * @brief Parsed server information structure
 */
typedef struct {
    char server_name[64];
    char machine_type[64];
    char versions[8][16];
    uint8_t num_versions;
    char uams[8][32];
    uint8_t num_uams;
    uint16_t server_flags;
} afp_server_info_t;

/**
 * @brief Enumerated directory entry metadata structure
 */
#define AFP_MAX_NAME_LEN 64
#define AFP_MAX_DIR_ENTRIES 64

typedef struct {
    char name[AFP_MAX_NAME_LEN];
    bool is_directory;
    bool is_invisible;        // True if Attributes bit 0 or FinderInfo fdFlags bit 14 (0x4000) is set
    uint16_t attributes;      // AFP Attributes bitmap (0x0001 = Invisible)
    uint32_t file_size;       // Data fork length (EOF)
    uint32_t rsrc_fork_len;   // Resource fork length
    uint8_t file_type;        // ProDOS file type ($FF=SYS, $06=BIN, $04=TXT, $0F=DIR, etc.)
    uint16_t aux_type;        // ProDOS aux type (e.g. $2000 load address)
    uint32_t create_date;     // AFP timestamp (seconds since Jan 1, 2000 or 1904)
    uint32_t mod_date;        // AFP timestamp
    uint32_t node_id;         // File/Directory Node ID (DirID)
} afp_file_entry_t;

typedef struct {
    uint16_t count;
    afp_file_entry_t entries[AFP_MAX_DIR_ENTRIES];
} afp_dir_listing_t;

#ifdef __cplusplus
}
#endif

#endif // DSI_PROTOCOL_H
