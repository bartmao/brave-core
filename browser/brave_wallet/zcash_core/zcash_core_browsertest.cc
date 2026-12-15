// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "base/memory/raw_ptr.h"
#include "base/test/test_future.h"
#include "brave/browser/brave_wallet/zcash_core/zcash_core_host_controller.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_core_client.h"
#include "brave/components/brave_wallet/common/web_ui_constants.h"
#include "brave/components/brave_wallet/common/zcash_core.mojom.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/test/base/chrome_test_utils.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_process_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/result_codes.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace brave_wallet {

namespace {

// Must match kMockCallPrefix in zcash_core_page.ts.
constexpr char kMockCallPrefix[] = "zcash-core mock: ";

using MockCallFuture =
    base::test::TestFuture<const std::optional<std::string>&,
                           const std::optional<std::string>&>;

}  // namespace

class ZCashCoreBrowserTest : public InProcessBrowserTest {
 protected:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    auto launcher =
        std::make_unique<ZCashCoreHostController>(browser()->profile());
    launcher_ = launcher.get();
    client_ = std::make_unique<ZCashCoreClient>(std::move(launcher));
  }

  void TearDownOnMainThread() override {
    launcher_ = nullptr;
    client_.reset();
    InProcessBrowserTest::TearDownOnMainThread();
  }

  ZCashCoreClient* client() { return client_.get(); }

  content::WebContents* host_web_contents() {
    return launcher_->GetWebContentsForTesting();
  }

 private:
  raw_ptr<ZCashCoreHostController> launcher_ = nullptr;
  std::unique_ptr<ZCashCoreClient> client_;
};

// The client launches the hidden page, which answers the call.
IN_PROC_BROWSER_TEST_F(ZCashCoreBrowserTest, MockCall) {
  MockCallFuture result;
  client()->MockCall("hello", result.GetCallback());
  EXPECT_EQ(result.Get<1>(), std::nullopt);
  EXPECT_EQ(result.Get<0>(), std::string(kMockCallPrefix) + "hello");
  EXPECT_TRUE(client()->IsBoundForTesting());
  ASSERT_TRUE(host_web_contents());
  EXPECT_EQ(host_web_contents()->GetLastCommittedURL(),
            GURL(kUntrustedZCashCoreURL));
  // The host runs off the record, apart from the user's profile.
  EXPECT_TRUE(
      Profile::FromBrowserContext(host_web_contents()->GetBrowserContext())
          ->IsOffTheRecord());
}

// A killed renderer fails nothing pending forever: the next call relaunches.
IN_PROC_BROWSER_TEST_F(ZCashCoreBrowserTest, RelaunchesAfterRendererKill) {
  MockCallFuture result;
  client()->MockCall("first", result.GetCallback());
  ASSERT_TRUE(result.Get<0>());

  auto* process = host_web_contents()->GetPrimaryMainFrame()->GetProcess();
  content::RenderProcessHostWatcher exit_watcher(
      process, content::RenderProcessHostWatcher::WATCH_FOR_PROCESS_EXIT);
  process->Shutdown(content::RESULT_CODE_KILLED);
  exit_watcher.Wait();

  MockCallFuture result2;
  client()->MockCall("second", result2.GetCallback());
  EXPECT_EQ(result2.Get<1>(), std::nullopt);
  EXPECT_EQ(result2.Get<0>(), std::string(kMockCallPrefix) + "second");
}

// The page binds nothing outside the launcher's hidden WebContents.
IN_PROC_BROWSER_TEST_F(ZCashCoreBrowserTest, NotBoundInRegularTab) {
  auto* web_contents = chrome_test_utils::GetActiveWebContents(this);
  ASSERT_TRUE(
      content::NavigateToURL(web_contents, GURL(kUntrustedZCashCoreURL)));
  EXPECT_FALSE(client()->IsBoundForTesting());
}

}  // namespace brave_wallet
