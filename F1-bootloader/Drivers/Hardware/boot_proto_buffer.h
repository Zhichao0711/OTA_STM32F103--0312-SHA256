#ifndef __BOOT_PROTO_BUFFER_H__
#define __BOOT_PROTO_BUFFER_H__

#include "main.h"

#define BOOT_PROTO_RX_BUF_SIZE   2048U
#define BOOT_PROTO_SUB_BUF_SIZE  1024U
#define BOOT_PROTO_PAGE_BUF_SIZE ST32F1_PAGE_SIZE

extern uint8_t g_boot_proto_rx_buf[BOOT_PROTO_RX_BUF_SIZE];
extern uint8_t g_boot_proto_sub_buf[BOOT_PROTO_SUB_BUF_SIZE];

#define BOOT_PROTO_PAGE_BUF (UpdataA.UpDatabuff)

#endif
