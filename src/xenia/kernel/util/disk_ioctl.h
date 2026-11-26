/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_DISK_IOCTL_H_
#define XENIA_KERNEL_UTIL_DISK_IOCTL_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// Resultado de NtDeviceIoControlFile (kernel 17559 0x8006D168) nas IOCTLs de
// disco: o NT monta o IRP e o driver preenche IoStatus (status em +16,
// Information em +20), que vai para o IO_STATUS_BLOCK.
//   Disco (0x8008EAB0): GET_DRIVE_GEOMETRY (0x70000) com saída < 8 dá
//     0xC000000D; senão grava {setores, 512} e Information = 8
//     (0x8008EBA4..D0). IOCTL desconhecida dá 0xC0000010 (0x8008EB48).
//   Partição (0x80149658) e 0x80149230: GET_PARTITION_INFO (0x74004) com
//     saída < 16 dá 0xC000000D; senão grava 16 bytes e Information = 16
//     (0x801496A4..CC, 0x80149268..8C).
constexpr uint32_t kIoctlDiskGetDriveGeometry = 0x70000;
constexpr uint32_t kIoctlDiskGetPartitionInfo = 0x74004;
constexpr uint32_t kDiskIoctlInvalidParameter = 0xC000000D;
constexpr uint32_t kDiskIoctlInvalidDeviceRequest = 0xC0000010;

struct DiskIoctlResult {
  uint32_t status;
  uint32_t information;  // bytes gravados na saída
};

inline DiskIoctlResult DiskIoctlStatus(uint32_t io_control_code,
                                       uint32_t output_buffer_len) {
  uint32_t needed;
  switch (io_control_code) {
    case kIoctlDiskGetDriveGeometry:
      needed = 8;
      break;
    case kIoctlDiskGetPartitionInfo:
      needed = 16;
      break;
    default:
      return {kDiskIoctlInvalidDeviceRequest, 0};
  }
  if (output_buffer_len < needed) {
    return {kDiskIoctlInvalidParameter, 0};
  }
  return {0, needed};
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_DISK_IOCTL_H_
