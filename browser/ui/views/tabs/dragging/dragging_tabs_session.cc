/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/views/tabs/dragging/dragging_tabs_session.h"

#include <optional>

#include "base/check.h"
#include "base/functional/bind.h"
#include "brave/browser/ui/sidebar/sidebar_utils.h"
#include "brave/browser/ui/views/tabs/brave_tab.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/tabs/dragging/drag_session_data.h"
#include "chrome/browser/ui/views/tabs/dragging/tab_drag_context.h"
#include "chrome/browser/ui/views/tabs/tab.h"
#include "content/public/browser/web_contents.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"

DraggingTabsSession::DraggingTabsSession(
    DragSessionData drag_data,
    TabDragContext& attached_context,
    TabDragPositioningDelegate& drag_position_delegate,
    bool initial_move,
    gfx::Point point_in_screen)
    : DraggingTabsSession_ChromiumImpl(drag_data,
                                       attached_context,
                                       drag_position_delegate,
                                       initial_move,
                                       point_in_screen) {}

DraggingTabsSession::~DraggingTabsSession() {
  ClearSplitTarget();
}

gfx::Point DraggingTabsSession::GetAttachedDragPoint(
    gfx::Point point_in_screen) {
  if (!is_showing_vertical_tabs_) {
    return DraggingTabsSession_ChromiumImpl::GetAttachedDragPoint(
        point_in_screen);
  }

  gfx::Point tab_loc(point_in_screen);
  views::View::ConvertPointFromScreen(base::to_address(attached_context_),
                                      &tab_loc);
  const int x = drag_data_.tab_drag_data_.front().pinned
                    ? tab_loc.x() - mouse_offset_
                    : 0;
  const int y = tab_loc.y() - mouse_y_offset_;
  return {x, y};
}

void DraggingTabsSession::MoveAttached(gfx::Point point_in_screen) {
  if (content::WebContents* target_contents =
          FindSplitTargetAtPoint(point_in_screen)) {
    last_point_in_screen_ = point_in_screen;
    if (candidate_split_target_contents_.get() != target_contents) {
      ClearSplitTarget();
      candidate_split_target_contents_ = target_contents->GetWeakPtr();
      split_dwell_timer_.Start(FROM_HERE, kSplitDwellDelay, this,
                               &DraggingTabsSession::OnSplitDwellTimerFired);
    }

    std::vector<views::View*> views(drag_data_.tab_drag_data_.size());
    for (size_t i = 0; i < drag_data_.tab_drag_data_.size(); ++i) {
      views[i] = drag_data_.tab_drag_data_[i].attached_view;
    }
    views::View* source_view =
        drag_data_.source_view_drag_data()->attached_view;
    drag_position_delegate_->LayoutDraggedViewsAt(
        views, source_view, GetAttachedDragPoint(point_in_screen),
        initial_move_);
    initial_move_ = false;
    if (is_showing_vertical_tabs_) {
      views::View::ConvertPointFromScreen(base::to_address(attached_context_),
                                          &point_in_screen);
      last_move_attached_context_loc_ = point_in_screen.y();
    }
    return;
  }

  ClearSplitTarget();

  DraggingTabsSession_ChromiumImpl::MoveAttached(point_in_screen);
  if (!is_showing_vertical_tabs_) {
    return;
  }

  // Unlike upstream, We always update coordinate, as we use y coordinate. Since
  // we don't have threshold there's no any harm for this.
  views::View::ConvertPointFromScreen(base::to_address(attached_context_),
                                      &point_in_screen);
  last_move_attached_context_loc_ = point_in_screen.y();
}

void DraggingTabsSession::ClearSplitTarget() {
  split_dwell_timer_.Stop();
  candidate_split_target_contents_.reset();
  if (split_target_contents_) {
    SetTabSplitDropHighlight(split_target_contents_.get(), false);
    split_target_contents_.reset();
  }
}

void DraggingTabsSession::OnSplitDwellTimerFired() {
  if (!candidate_split_target_contents_) {
    return;
  }
  TabStripModel* attached_model = attached_context_->GetTabStripModel();
  if (attached_model->GetIndexOfWebContents(
          candidate_split_target_contents_.get()) == TabStripModel::kNoTab) {
    candidate_split_target_contents_.reset();
    return;
  }
  split_target_contents_ = candidate_split_target_contents_;
  SetTabSplitDropHighlight(split_target_contents_.get(), true);
}

void DraggingTabsSession::SetTabSplitDropHighlight(
    content::WebContents* contents,
    bool highlight) {
  if (!contents) {
    return;
  }
  views::View* tab_view = attached_context_->GetTabForContents(contents);
  if (auto* brave_tab = views::AsViewClass<BraveTab>(tab_view)) {
    brave_tab->SetSplitDropTarget(highlight);
  }
}

content::WebContents* DraggingTabsSession::FindSplitTargetAtPoint(
    gfx::Point point_in_screen) const {
  if (drag_data_.num_dragging_tabs() != 1 ||
      drag_data_.group_header_drag_data_.has_value()) {
    return nullptr;
  }

  TabStripModel* attached_model = attached_context_->GetTabStripModel();
  content::WebContents* dragged_contents = drag_data_.tab_drag_data_[0].contents;
  if (!dragged_contents) {
    return nullptr;
  }

  const int dragged_index =
      attached_model->GetIndexOfWebContents(dragged_contents);
  if (dragged_index == TabStripModel::kNoTab ||
      attached_model->GetSplitForTab(dragged_index).has_value() ||
      sidebar::IsWebPanelTab(attached_model->GetTabAtIndex(dragged_index))) {
    return nullptr;
  }

  const bool dragged_pinned = attached_model->IsTabPinned(dragged_index);
  const gfx::Point point_in_context = views::View::ConvertPointFromScreen(
      base::to_address(attached_context_), point_in_screen);

  for (int i = 0; i < attached_model->count(); ++i) {
    if (i == dragged_index) {
      continue;
    }
    if (attached_model->GetSplitForTab(i).has_value() ||
        attached_model->IsTabPinned(i) != dragged_pinned ||
        sidebar::IsWebPanelTab(attached_model->GetTabAtIndex(i))) {
      continue;
    }
    if (const auto group = attached_model->GetTabGroupForTab(i);
        group.has_value() && attached_model->IsGroupCollapsed(*group)) {
      continue;
    }

    const views::View* const tab_view = drag_position_delegate_->GetTabAt(i);
    if (!tab_view || !tab_view->GetVisible() || !tab_view->parent()) {
      continue;
    }

    const gfx::Rect tab_bounds = ToEnclosingRect(
        views::View::ConvertRectToTarget(tab_view->parent(),
                                         base::to_address(attached_context_),
                                         gfx::RectF(tab_view->bounds())));
    if (!tab_bounds.Contains(point_in_context)) {
      continue;
    }

    gfx::Rect split_zone = tab_bounds;
    const bool is_vertical_layout =
        is_showing_vertical_tabs_ && !attached_model->IsTabPinned(i);
    if (is_vertical_layout) {
      split_zone.Inset(gfx::Insets::VH(tab_bounds.height() / 4, 0));
    } else {
      split_zone.Inset(gfx::Insets::VH(0, tab_bounds.width() / 4));
    }
    if (split_zone.Contains(point_in_context)) {
      return attached_model->GetWebContentsAt(i);
    }
  }
  return nullptr;
}

std::optional<tab_groups::TabGroupId>
DraggingTabsSession::CalculateGroupForDraggedTabs(int to_index) {
  if (!is_showing_vertical_tabs_) {
    return DraggingTabsSession_ChromiumImpl::CalculateGroupForDraggedTabs(
        to_index);
  }

  TabStripModel* attached_model = attached_context_->GetTabStripModel();

  // If a group is moved, the drag cannot be inserted into another group.
  for (const TabDragData& tab_drag_datum : drag_data_.tab_drag_data_) {
    if (tab_drag_datum.is_group_header) {
      return std::nullopt;
    }
  }

  // Pinned tabs cannot be grouped, so we only change the group membership of
  // unpinned tabs.
  std::vector<int> selected_unpinned;
  for (size_t selected_index : attached_model->selection_model()
                                   .GetListSelectionModel()
                                   .selected_indices()) {
    if (!attached_model->IsTabPinned(selected_index)) {
      selected_unpinned.push_back(selected_index);
    }
  }

  if (selected_unpinned.empty()) {
    return std::nullopt;
  }

  // Get the proposed tabstrip model assuming the selection has taken place.
  auto [previous_index, next_index] =
      attached_model->GetAdjacentTabsAfterSelectedMove(GetPassKey(), to_index);
  std::optional<tab_groups::TabGroupId> previous_group =
      previous_index.has_value()
          ? attached_model->GetTabGroupForTab(previous_index.value())
          : std::nullopt;
  std::optional<tab_groups::TabGroupId> next_group =
      next_index.has_value()
          ? attached_model->GetTabGroupForTab(next_index.value())
          : std::nullopt;
  std::optional<tab_groups::TabGroupId> current_group =
      attached_model->GetTabGroupForTab(selected_unpinned[0]);

  // We're in the middle of two tabs with the same group membership, or both
  // sides are ungrouped.
  if (previous_group == next_group) {
    return previous_group;
  }

  // If the tabs on the previous and next have different group memberships,
  // including if one is ungrouped or nonexistent, change the group of the
  // dragged tab based on whether it is "leaning" toward the previous or the
  // next of the gap. If the tab is centered in the gap, make the tab
  // ungrouped.

  const views::View* top_most_selected_tab =
      drag_position_delegate_->GetTabAt(selected_unpinned[0]);

  const int buffer = top_most_selected_tab->height() / 4;

  const auto tab_bounds_in_drag_context_coords = [this](int model_index) {
    const views::View* const tab =
        drag_position_delegate_->GetTabAt(model_index);
    return ToEnclosingRect(views::View::ConvertRectToTarget(
        tab->parent(), base::to_address(attached_context_),
        gfx::RectF(tab->bounds())));
  };

  // Use the top edge for a reliable fallback, e.g. if this is the topmost
  // tab or there is a group header to the immediate top.
  int top_edge =
      previous_index.has_value()
          ? tab_bounds_in_drag_context_coords(previous_index.value()).bottom()
          : 0;

  // Extra polish: Prefer staying in an existing group, if any. This prevents
  // tabs at the edge of the group from flickering between grouped and
  // ungrouped. It also gives groups a slightly "sticky" feel while dragging.
  if (previous_group.has_value() && previous_group == current_group) {
    top_edge += buffer;
  }
  if (next_group.has_value() && next_group == current_group && top_edge > 0) {
    top_edge -= buffer;
  }

  const int top_most_selected_y_position = top_most_selected_tab->y();

  if (previous_group.has_value() &&
      !attached_model->IsGroupCollapsed(previous_group.value()) &&
      top_most_selected_y_position <= top_edge - buffer) {
    return previous_group;
  }
  if ((top_most_selected_y_position >= top_edge + buffer) &&
      next_group.has_value() &&
      !attached_model->IsGroupCollapsed(next_group.value())) {
    return next_group;
  }
  return std::nullopt;
}
