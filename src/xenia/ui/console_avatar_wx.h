/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_UI_CONSOLE_AVATAR_WX_H_
#define XENIA_UI_CONSOLE_AVATAR_WX_H_

#include <memory>

#include <wx/geometry.h>
#include <wx/image.h>

#include "xenia/kernel/xam/xam_avatar_assets.h"

class wxGraphicsContext;

namespace xe {
namespace ui {

// The profile's console avatar, as the dashboard's avatar editor
// (AvatarEditor.xex in system update 17559) draws it. The parts, textures,
// colours and skeleton come from the emulated xam (avatar::BuildHostAvatar,
// out of the user's own AvatarAssetPack); this side only shades and poses
// them, following the editor's pixel shaders and the light it sets:
//
// - clothes and body (shader C45069093C5A1275): the diffuse map, blended
//   towards R * colour 0x16 + G * 0x17 + B * 0x18 by the colour mask's
//   alpha, then the decal over it by its alpha;
// - the head (shader FB79EB740C314B1F): six layers, each blended over the
//   last by its alpha towards R * its colour + G + B * skin (the base layer
//   uses colours 7 and 8 for R and G, the eye shadow layer only R);
// - times the vertex's ambient occlusion, then lit by an ambient term and
//   three directional lights, plus a rim term.
class ConsoleAvatarModel;

std::shared_ptr<const ConsoleAvatarModel> PrepareConsoleAvatar(
    const kernel::xam::avatar::HostAvatar& avatar);

// The avatar rendered at |width| x |height| with alpha, and where its feet
// are: |ground_y| from the top, and |scale| pixels per metre.
wxImage RenderConsoleAvatar(const ConsoleAvatarModel& model, int width,
                            int height, double time, double yaw, double wave,
                            double* ground_y, double* scale);

// Where the camera looks: |zoom| 1 frames the whole figure and more comes
// closer (up to 6); |focus| is the height it closes in on, a fraction of the
// figure from the soles (0) to the top of the head (1).
struct ConsoleAvatarCamera {
  double zoom = 1.0;
  double focus = 0.5;
};
wxImage RenderConsoleAvatar(const ConsoleAvatarModel& model, int width,
                            int height, double time, double yaw, double wave,
                            const ConsoleAvatarCamera& camera,
                            double* ground_y, double* scale);

// How tall the figure stands, soles to the top of the head, in metres.
double ConsoleAvatarHeight(const ConsoleAvatarModel& model);

// Draws the avatar fitted in |rect|, arms down in an idle loop driven by
// |time| (seconds), turned by |yaw| radians, with |wave| in [0, 1] blending
// in a wave of the right hand.
void DrawConsoleAvatar(wxGraphicsContext* gc, const wxRect2DDouble& rect,
                       const ConsoleAvatarModel& model, double time,
                       double yaw, double wave);

}  // namespace ui
}  // namespace xe

#endif  // XENIA_UI_CONSOLE_AVATAR_WX_H_
