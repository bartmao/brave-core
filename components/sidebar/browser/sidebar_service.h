/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_SIDEBAR_BROWSER_SIDEBAR_SERVICE_H_
#define BRAVE_COMPONENTS_SIDEBAR_BROWSER_SIDEBAR_SERVICE_H_

#include <optional>
#include <string>
#include <vector>

#include "base/gtest_prod_util.h"
#include "base/memory/raw_ptr.h"
#include "base/observer_list.h"
#include "base/observer_list_types.h"
#include "brave/components/sidebar/browser/sidebar_item.h"
#include "brave/components/sidebar/browser/sidebar_p3a.h"
#include "components/keyed_service/core/keyed_service.h"
#include "components/prefs/pref_change_registrar.h"

class PrefRegistrySimple;
class PrefService;

namespace sidebar {

struct SidebarItemUpdate {
  size_t index = 0;
  bool title_updated = false;
  bool url_updated = false;
  bool panel_type_updated = false;
  bool use_mobile_user_agent_updated = false;

  bool operator==(const SidebarItemUpdate& update) const;
};

// This manages per-context persisted sidebar items list.
class SidebarService : public KeyedService {
 public:
  enum class ShowSidebarOption {
    kShowAlways = 0,
    kShowOnMouseOver,
    // Deprecated since 2022 and never set. The value is kept only so the
    // options after it keep their persisted numbering - don't reuse it.
    kShowOnClick,
    kShowNever,
  };

  class Observer : public base::CheckedObserver {
   public:
    virtual void OnItemAdded(const SidebarItem& item, size_t index) {}
    virtual void OnItemMoved(const SidebarItem& item, size_t from, size_t to) {}
    virtual void OnWillRemoveItem(const SidebarItem& item, size_t index) {}
    virtual void OnItemRemoved(const SidebarItem& item, size_t index) {}
    virtual void OnItemUpdated(const SidebarItem& item,
                               const SidebarItemUpdate& update) {}
    virtual void OnShowSidebarOptionChanged(ShowSidebarOption option) {}

   protected:
    ~Observer() override = default;
  };

  static void RegisterProfilePrefs(PrefRegistrySimple* registry,
                                   ShowSidebarOption default_show_option);

  SidebarService(
      PrefService* prefs,
      const std::vector<SidebarItem::BuiltInItemType>& default_builtin_items);
  ~SidebarService() override;

  const std::vector<SidebarItem>& items() const { return items_; }

  void AddItem(const SidebarItem& item);
  void RemoveItemAt(int index);
  void MoveItem(size_t from, size_t to);

  // Only non-builtin type is editable.
  // `old_item.url` acts like an id to find the item to update - it isn't
  // otherwise required to be the exact, current stored item. Only `url`,
  // `title`, `panel_type` and `use_mobile_user_agent` are applied from
  // `new_item`.
  void UpdateItem(const SidebarItem& old_item, const SidebarItem& new_item);

  void AddObserver(Observer* observer);
  void RemoveObserver(Observer* observer);

  // Re-evaluates built-in items and removes any that are no longer
  // available (e.g. disabled by policy).
  void RefreshBuiltInItems();

  std::vector<SidebarItem> GetHiddenDefaultSidebarItems() const;
  ShowSidebarOption GetSidebarShowOption() const;
  void SetSidebarShowOption(ShowSidebarOption show_options);

  std::optional<SidebarItem> GetDefaultPanelItem() const;
  bool IsEditableItemAt(size_t index) const;

  size_t GetDefaultSidebarItemsCountForTesting() const;

  SidebarService(const SidebarService&) = delete;
  SidebarService& operator=(const SidebarService&) = delete;

 private:
  FRIEND_TEST_ALL_PREFIXES(SidebarServiceTest, AddRemoveItems);
  FRIEND_TEST_ALL_PREFIXES(SidebarBrowserTest, ItemAddedBubbleAnchorViewTest);
  FRIEND_TEST_ALL_PREFIXES(SidebarBrowserTest, ItemAddedScrollTest);
  FRIEND_TEST_ALL_PREFIXES(SidebarBrowserTest,
                           DisabledItemsTestWithGuestWindow);
  // Parameterized test fixture friends (V1/V2 testing)
  FRIEND_TEST_ALL_PREFIXES(SidebarBrowserTestV1AndV2,
                           ItemAddedBubbleAnchorViewTest);
  FRIEND_TEST_ALL_PREFIXES(SidebarBrowserTestV1AndV2, ItemAddedScrollTest);

  void LoadSidebarItems();
  // Steps of LoadSidebarItems(). Each consumes the built-in items it accounts
  // for out of `pending_defaults`, leaving the ones this profile has never
  // been shown.
  void LoadStoredItems(std::vector<SidebarItem>& pending_defaults);
  void RemoveUserHiddenDefaults(std::vector<SidebarItem>& pending_defaults);
  void InsertUnseenDefaults(std::vector<SidebarItem>& pending_defaults);

  void UpdateSidebarItemsToPrefStore();
  std::vector<SidebarItem> GetDefaultSidebarItems() const;

  // Whether `type` may be offered right now, per policy, feature flag and
  // opt-in state.
  bool IsBuiltInItemAvailable(SidebarItem::BuiltInItemType type) const;
  // The presentation properties of `type`. Only valid for an available type.
  SidebarItem MakeBuiltInItem(SidebarItem::BuiltInItemType type) const;
  // Composes the two above: std::nullopt when `type` isn't available.
  std::optional<SidebarItem> GetBuiltInItemForType(
      SidebarItem::BuiltInItemType type) const;

  std::vector<SidebarItem::BuiltInItemType> GetCurrentlyPresentBuiltInTypes()
      const;
  void OnBuiltInItemAvailabilityChanged();
  void OnShowSidebarOptionChanged();

  size_t GetBuiltInItemIndexToInsert(const std::vector<SidebarItem>& items,
                                     const SidebarItem& item) const;

  void AddItemAtForTesting(const SidebarItem& item, size_t index);

  raw_ptr<PrefService> prefs_ = nullptr;

  std::vector<SidebarItem> items_;

  p3a::SidebarP3A sidebar_p3a_;

  const std::vector<SidebarItem::BuiltInItemType> default_builtin_items_;
  base::ObserverList<Observer> observers_;
  PrefChangeRegistrar pref_change_registrar_;
};

}  // namespace sidebar

#endif  // BRAVE_COMPONENTS_SIDEBAR_BROWSER_SIDEBAR_SERVICE_H_
