/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_HDCP_H_
#define XENIA_KERNEL_UTIL_HDCP_H_

#include <cstdint>
#include <vector>

namespace xe {
namespace kernel {
namespace util {

// VdRegisterHDCPNotification(n, reg) (kernel 17559, 0x800BB848): n+0 rotina,
// n+8 prioridade (int32), n+12 LIST_ENTRY. reg != 0 insere em ordem
// decrescente de prioridade, iguais depois das já presentes, sem checar
// duplicata; reg == 0 tira n da lista se estiver nela.
class HdcpNotificationList {
 public:
  struct Entry {
    uint32_t address;
    int32_t priority;
  };

  void Register(uint32_t address, int32_t priority) {
    auto it = entries_.begin();
    while (it != entries_.end() && it->priority >= priority) {
      ++it;
    }
    entries_.insert(it, Entry{address, priority});
  }

  void Unregister(uint32_t address) {
    for (auto it = entries_.begin(); it != entries_.end(); ++it) {
      if (it->address == address) {
        entries_.erase(it);
        return;
      }
    }
  }

  const std::vector<Entry>& entries() const { return entries_; }

 private:
  std::vector<Entry> entries_;
};

// VdEnableHDCP(enable) (kernel 17559, 0x800BC7D8 -> 0x800BC178) devolve um
// código pequeno (não NTSTATUS). Sem saída HDMI (global 0x80186218 != 1, que é
// 1 só para os tipos de saída 4 e 8, 0x800C6A54..70) devolve 4 antes de olhar
// o argumento; desligar devolve 0; ligar exige respostas do encoder pelo I2C,
// e encoder que não responde dá 4 (0x800BC218/22C/240).
constexpr uint32_t kHdcpStatusOk = 0;
constexpr uint32_t kHdcpStatusFailed = 4;

inline uint32_t HdcpEnableStatus(bool hdmi_output, bool enable) {
  if (!hdmi_output) {
    return kHdcpStatusFailed;
  }
  return enable ? kHdcpStatusFailed : kHdcpStatusOk;
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_HDCP_H_
