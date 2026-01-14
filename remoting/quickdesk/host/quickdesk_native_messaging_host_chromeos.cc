// Copyright 2018 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "remoting/quickdesk/host/quickdesk_native_messaging_host_chromeos.h"

#include <memory>
#include <utility>

#include "base/memory/scoped_refptr.h"
#include "remoting/host/chromeos/browser_interop.h"
#include "remoting/host/chromoting_host_context.h"
#include "remoting/quickdesk/host/quickdesk_native_messaging_host.h"
#include "remoting/host/policy_watcher.h"

namespace remoting {

std::unique_ptr<extensions::NativeMessageHost>
CreateQuickDeskNativeMessagingHostForChromeOS(
    content::BrowserContext* browser_context) {
  auto browser_interop = base::MakeRefCounted<BrowserInterop>();

  return std::make_unique<QuickDeskNativeMessagingHost>(
      /*needs_elevation=*/false, browser_interop->CreatePolicyWatcher(),
      browser_interop->CreateChromotingHostContext(browser_context),
      std::make_unique<QuickDeskHostFactory>());
}

}  // namespace remoting
