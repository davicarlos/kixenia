/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_EXTRA_AV_CODECS_H_
#define XENIA_KERNEL_UTIL_EXTRA_AV_CODECS_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// Estado de um descritor de XamLoadExtraAVCodecs (xam 17559: 0x81A814E4 para
// dash.ExtraAVCodecs.xex, 0x81A81510 para dash.ExtraAVCodecs2.xex). No
// descritor: +4 módulo, +8 export 1, +40 contagem.
struct ExtraAVCodecsState {
  uint32_t module = 0;
  uint32_t proc = 0;
  uint32_t refcount = 0;
  // The descriptor's critical section (+12), a guest one; 0 until made.
  uint32_t lock = 0;
};

constexpr uint32_t kExtraAVCodecsEPointer = 0x80004003;

// xam 17559, 0x8168ECD0 (ordinais 0x7DC e 0x7E3). Com out nulo devolve
// E_POINTER. Na primeira carga zera *out, carrega o XEX do cache Xdf
// (load(&module) devolve HRESULT) e busca o export 1
// (resolve(module, &proc) devolve NTSTATUS). Erro na carga devolve o HRESULT
// sem mexer na contagem; erro no export descarrega o módulo e devolve
// status | 0x10000000. Com sucesso grava *out = proc e soma 1 à contagem.
template <typename Load, typename Resolve, typename Unload>
uint32_t LoadExtraAVCodecs(ExtraAVCodecsState& state, uint32_t* out,
                           Load load, Resolve resolve, Unload unload) {
  if (!out) {
    return kExtraAVCodecsEPointer;
  }
  uint32_t result = 0;
  if (state.refcount == 0) {
    *out = 0;
    result = load(&state.module);
    if (static_cast<int32_t>(result) < 0) {
      return result;
    }
    uint32_t status = resolve(state.module, &state.proc);
    if (static_cast<int32_t>(status) < 0) {
      result = status | 0x10000000;
      unload(state.module);
      state.module = 0;
      *out = 0;
      return result;
    }
  }
  *out = state.proc;
  state.refcount++;
  return result;
}

// xam 17559, 0x8168EDB0 (ordinais 0x7DD e 0x7E4). Tira 1 da contagem; ao
// chegar a 0 descarrega o módulo e zera módulo e export.
template <typename Unload>
void UnloadExtraAVCodecs(ExtraAVCodecsState& state, Unload unload) {
  if (state.refcount == 0) {
    return;
  }
  if (--state.refcount != 0) {
    return;
  }
  if (state.module) {
    unload(state.module);
    state.module = 0;
    state.proc = 0;
  }
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_EXTRA_AV_CODECS_H_
