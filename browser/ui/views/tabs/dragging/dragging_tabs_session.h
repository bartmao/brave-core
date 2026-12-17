/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_VIEWS_TABS_DRAGGING_DRAGGING_TABS_SESSION_H_
#define BRAVE_BROWSER_UI_VIEWS_TABS_DRAGGING_DRAGGING_TABS_SESSION_H_

#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "chrome/browser/ui/views/tabs/dragging/dragging_tabs_session.h"

namespace content {
class WebContents;
}  // namespace content

class DraggingTabsSession : public DraggingTabsSession_ChromiumImpl {
 public:
  static constexpr base::TimeDelta kSplitDwellDelay = base::Milliseconds(200);

  explicit DraggingTabsSession(
      DragSessionData drag_data,
      TabDragContext& attached_context,
      TabDragPositioningDelegate& drag_position_delegate,
      bool initial_move,
      gfx::Point point_in_screen);
  ~DraggingTabsSession() override;

  void set_mouse_y_offset(int offset) { mouse_y_offset_ = offset; }
  void set_is_showing_vertical_tabs(bool show) {
    is_showing_vertical_tabs_ = show;
  }
  content::WebContents* split_target_contents() const {
    return split_target_contents_.get();
  }
  void ClearSplitTarget();

  // DraggingTabSessionChromium:
  gfx::Point GetAttachedDragPoint(gfx::Point point_in_screen) override;
  void MoveAttached(gfx::Point point_in_screen) override;
  std::optional<tab_groups::TabGroupId> CalculateGroupForDraggedTabs(
      int to_index) override;

 private:
  content::WebContents* FindSplitTargetAtPoint(
      gfx::Point point_in_screen) const;
  void OnSplitDwellTimerFired();
  void SetTabSplitDropHighlight(content::WebContents* contents, bool highlight);

  int mouse_y_offset_ = 0;
  bool is_showing_vertical_tabs_ = false;
  base::OneShotTimer split_dwell_timer_;
  base::WeakPtr<content::WebContents> candidate_split_target_contents_;
  base::WeakPtr<content::WebContents> split_target_contents_;
};

#endif  // BRAVE_BROWSER_UI_VIEWS_TABS_DRAGGING_DRAGGING_TABS_SESSION_H_
