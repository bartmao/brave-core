/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/views/tabs/dragging/tab_drag_controller.h"

#include <algorithm>
#include <optional>
#include <set>
#include <utility>

#include "base/check.h"
#include "base/check_op.h"
#include "base/feature_list.h"
#include "base/memory/weak_ptr.h"
#include "brave/browser/ui/sidebar/sidebar_utils.h"
#include "brave/browser/ui/tabs/brave_tab_prefs.h"
#include "brave/browser/ui/tabs/public/vertical_tab_controller.h"
#include "brave/browser/ui/views/frame/brave_browser_view.h"
#include "brave/browser/ui/views/frame/vertical_tabs/vertical_tab_strip_container_view.h"
#include "brave/browser/ui/views/frame/vertical_tabs/vertical_tab_strip_region_view.h"
#include "brave/browser/ui/views/tabs/brave_tab_strip_layout_helper.h"
#include "brave/browser/ui/views/tabs/dragging/dragging_tabs_session.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_features.h"
#include "chrome/browser/ui/tabs/features.h"
#include "chrome/browser/ui/tabs/split_tab_metrics.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/tabs/dragging/tab_drag_context.h"
#include "chrome/browser/ui/views/tabs/dragging/window_finder.h"
#include "chrome/browser/ui/views/tabs/tab.h"
#include "components/prefs/pref_service.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/tabs/public/tab_group.h"
#include "content/public/browser/web_contents.h"
#include "ui/views/view_utils.h"

BraveTabDragController::BraveTabDragController() = default;

BraveTabDragController::~BraveTabDragController() = default;

BraveTabDragController::Liveness BraveTabDragController::Init(
    TabDragContext* source_context,
    views::View* source_view,
    const std::vector<views::View*>& dragging_views,
    const gfx::Point& offset_from_source_view,
    ui::ListSelectionModel initial_selection_model,
    ui::mojom::DragEventSource event_source) {
  if (TabDragController::Init(source_context, source_view, dragging_views,
                              offset_from_source_view, initial_selection_model,
                              event_source) ==
      BraveTabDragController::BraveTabDragController::Liveness::kDeleted) {
    return BraveTabDragController::BraveTabDragController::Liveness::kDeleted;
  }

  offset_from_first_dragged_view_ = offset_from_source_view;

  auto* widget = source_view->GetWidget();
  DCHECK(widget);
  const auto* browser =
      BrowserView::GetBrowserViewForNativeWindow(widget->GetNativeWindow())
          ->browser();

  if (base::FeatureList::IsEnabled(tabs::kBraveSharedPinnedTabs) &&
      browser->GetProfile()->GetPrefs()->GetBoolean(
          brave_tabs::kSharedPinnedTab)) {
    if (std::ranges::any_of(dragging_views, [](views::View* view) {
          // We don't allow sharable pinned tabs to be detached.
          const Tab* tab = views::AsViewClass<Tab>(view);
          return tab && tab->data().pinned;
        })) {
      detach_behavior_ = DetachBehavior::kNotDetachable;
    }
  }

  is_showing_vertical_tabs_ =
      VerticalTabController::From(browser)->ShouldShowBraveVerticalTabs();

  return BraveTabDragController::BraveTabDragController::Liveness::kAlive;
}

void BraveTabDragController::StartDraggingTabsSession(
    bool initial_move,
    gfx::Point start_point_in_screen) {
  TabDragController::StartDraggingTabsSession(initial_move,
                                              start_point_in_screen);
  CHECK(dragging_tabs_session_);
  dragging_tabs_session_->set_mouse_y_offset(
      offset_from_first_dragged_view_.y());
  dragging_tabs_session_->set_is_showing_vertical_tabs(
      is_showing_vertical_tabs_);

  // Vertical tabs can render a dragged tree-tab subtree as a partially
  // overlapping stack (see CalculateBoundsForVerticalDraggedViews). Children
  // added later paint on top by default (see
  // TabDragContextImpl::PaintChildren / ZOrderableTabContainerElement), which
  // would otherwise let the last dragged view cover all the others. Fix the
  // paint order once here rather than on every drag layout pass.
  if (is_showing_vertical_tabs_) {
    tabs::ReorderDraggedViewsForStacking(attached_context_,
                                         drag_data_.attached_views());
  }
}

void BraveTabDragController::DetachAndAttachToNewContext(
    ReleaseCapture release_capture,
    TabDragContext* target_context) {
  if (!is_showing_vertical_tabs_) {
    TabDragController::DetachAndAttachToNewContext(release_capture,
                                                   target_context);
    return;
  }

  auto get_region_view = [this] {
    auto* browser_view =
        BraveBrowserView::From(BrowserView::GetBrowserViewForNativeWindow(
            GetAttachedBrowserWidget()->GetNativeWindow()));
    DCHECK(browser_view);

    auto* container_view = browser_view->vertical_tab_strip_container_view();
    DCHECK(container_view);

    auto* region_view = container_view->vertical_tab_strip_region_view();
    DCHECK(region_view);

    return region_view;
  };

  if (!vertical_tab_state_resetter_) {
    // In case it was the very first drag-and-drop source, this could be null.
    // But we also still need to collapse it when detaching tabs in to new
    // browser. So call ExpandTabStripForDragging() so that it can be collapsed
    // in the same manner.
    auto* region_view = get_region_view();
    vertical_tab_state_resetter_ = region_view->ExpandTabStripForDragging();
  }

  TabDragController::DetachAndAttachToNewContext(release_capture,
                                                 target_context);

  auto* region_view = get_region_view();

  vertical_tab_state_resetter_ = region_view->ExpandTabStripForDragging();
  // Relayout tabs with expanded bounds.
  attached_context_->GetPositioningDelegate()->ForceLayout();
}

void BraveTabDragController::CompleteDrag() {
  base::WeakPtr<content::WebContents> dragged_contents;
  base::WeakPtr<content::WebContents> split_target_contents;
  TabStripModel* target_model =
      attached_context_ ? attached_context_->GetTabStripModel() : nullptr;

  if (dragging_tabs_session_ && drag_data_.num_dragging_tabs() == 1 &&
      !drag_data_.group_header_drag_data_.has_value()) {
    if (drag_data_.tab_drag_data_[0].contents) {
      dragged_contents = drag_data_.tab_drag_data_[0].contents->GetWeakPtr();
    }
    if (content::WebContents* target =
            dragging_tabs_session_->split_target_contents()) {
      split_target_contents = target->GetWeakPtr();
    }
    dragging_tabs_session_->ClearSplitTarget();
  }

  TabDragController::CompleteDrag();

  if (!target_model || !dragged_contents || !split_target_contents ||
      dragged_contents.get() == split_target_contents.get()) {
    return;
  }

  const int target_index =
      target_model->GetIndexOfWebContents(split_target_contents.get());
  const int dragged_index =
      target_model->GetIndexOfWebContents(dragged_contents.get());
  if (target_index == TabStripModel::kNoTab ||
      dragged_index == TabStripModel::kNoTab ||
      target_index == dragged_index) {
    return;
  }

  if (target_model->GetSplitForTab(target_index).has_value() ||
      target_model->GetSplitForTab(dragged_index).has_value() ||
      target_model->IsTabPinned(target_index) !=
          target_model->IsTabPinned(dragged_index) ||
      sidebar::IsWebPanelTab(target_model->GetTabAtIndex(target_index)) ||
      sidebar::IsWebPanelTab(target_model->GetTabAtIndex(dragged_index))) {
    return;
  }

  target_model->AddToNewSplit(
      {target_index, dragged_index},
      split_tabs::SplitTabVisualData(split_tabs::SplitTabLayout::kSideBySide),
      split_tabs::SplitTabCreatedSource::kDragAndDropTab);

  const int new_dragged_index =
      target_model->GetIndexOfWebContents(dragged_contents.get());
  if (new_dragged_index != TabStripModel::kNoTab) {
    target_model->ActivateTabAt(new_dragged_index);
  }
}
