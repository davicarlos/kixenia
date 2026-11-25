/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_VD_SYSTEM_COMMAND_BUFFER_H_
#define XENIA_KERNEL_UTIL_VD_SYSTEM_COMMAND_BUFFER_H_

#include <cstdint>
#include <cstring>

namespace xe {
namespace kernel {
namespace util {

// Buffer de comandos de sistema do driver de vídeo, lido no kernel 17559
// (objeto do driver em 0x80170E70; a imagem começa com +0 = 1 e as três
// marcas = 1). Um anel de 3 slots de 148 bytes:
//   VdSetSystemCommandBuffer (0x800C8AB8): escrita = (escrita + 1) % 3,
//     set_count++, copia 148 bytes para o slot e zera a marca dele.
//   VdGetSystemCommandBuffer (0x800C8B48) e o helper 0x800C8990: se
//     get_count != set_count, leitura = (leitura + 1) % 3 e get_count++;
//     depois last_id += 2, marca[leitura] = last_id, devolve last_id e copia o
//     slot de leitura (sem Set nova repete o slot, só o identificador sobe).
//   VdQuerySystemCommandBuffer (0x800C8A08): sem endereço do identificador da
//     GPU devolve 0; m = marca[(escrita + 1) % 3]; m == 0 devolve 0 (nunca
//     espera); senão r = (last_id - m) >= (last_id - gpu) sem sinal; com r e
//     saída não nula, consome como o Get. Devolve r.
//   VdSetSystemCommandBufferGpuIdentifierAddress (0x800C8940): guarda o
//     endereço que a GPU atualiza com o identificador já processado.
// Comparação de 0x800C8A6C..0x800C8A84 (subfc/subfe/addic.): sem sinal.
inline uint32_t VdSystemCommandBufferReady(uint32_t last_id, uint32_t mark,
                                           uint32_t gpu_value) {
  return (last_id - mark) >= (last_id - gpu_value) ? 1u : 0u;
}

class VdSystemCommandBufferState {
 public:
  static constexpr uint32_t kSlotCount = 3;
  static constexpr uint32_t kSlotSize = 148;

  void Set(const uint8_t* source) {
    write_index_ = write_index_ + 1 >= kSlotCount ? 0 : write_index_ + 1;
    ++set_count_;
    std::memcpy(slots_[write_index_], source, kSlotSize);
    marks_[write_index_] = 0;
  }

  // Copia o slot para dest (148 bytes) e devolve o identificador.
  uint32_t Get(uint8_t* dest) {
    if (get_count_ != set_count_) {
      read_index_ = read_index_ + 1 >= kSlotCount ? 0 : read_index_ + 1;
      ++get_count_;
    }
    last_id_ += 2;
    marks_[read_index_] = last_id_;
    std::memcpy(dest, slots_[read_index_], kSlotSize);
    return last_id_;
  }

  // gpu_value = o valor em *gpu_identifier_address (lido pelo chamador).
  uint32_t Query(uint32_t gpu_value, uint8_t* dest) {
    if (!gpu_identifier_address_) {
      return 0;
    }
    const uint32_t mark = marks_[(write_index_ + 1) % kSlotCount];
    if (!mark) {
      return 0;
    }
    const uint32_t ready = VdSystemCommandBufferReady(last_id_, mark, gpu_value);
    if (ready && dest) {
      Get(dest);
    }
    return ready;
  }

  void SetGpuIdentifierAddress(uint32_t address) {
    gpu_identifier_address_ = address;
  }
  uint32_t gpu_identifier_address() const { return gpu_identifier_address_; }
  uint32_t last_id() const { return last_id_; }
  uint32_t mark(uint32_t index) const { return marks_[index]; }
  uint32_t write_index() const { return write_index_; }
  uint32_t read_index() const { return read_index_; }

 private:
  uint32_t last_id_ = 1;
  uint32_t marks_[kSlotCount] = {1, 1, 1};
  uint8_t slots_[kSlotCount][kSlotSize] = {};
  uint32_t gpu_identifier_address_ = 0;
  uint32_t set_count_ = 0;
  uint32_t get_count_ = 0;
  uint32_t write_index_ = 0;
  uint32_t read_index_ = 0;
};

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_VD_SYSTEM_COMMAND_BUFFER_H_
