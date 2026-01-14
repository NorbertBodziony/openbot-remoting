// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Temporary stub implementation for QuickDeskConfirmationDialog
// This will be replaced with Qt IPC-based implementation

#include "remoting/quickdesk/host/quickdesk_confirmation_dialog.h"

#include "base/functional/callback.h"
#include "base/logging.h"
#include "base/notreached.h"

namespace remoting {

// Stub dialog implementation that always accepts
class QuickDeskConfirmationDialogStub : public QuickDeskConfirmationDialog {
 public:
  QuickDeskConfirmationDialogStub() = default;
  ~QuickDeskConfirmationDialogStub() override = default;

  void Show(const std::string& remote_user_email,
            ResultCallback callback) override {
    // TODO: Replace with Qt IPC-based dialog
    // For now, auto-accept all connections
    LOG(WARNING) << "QuickDesk stub dialog: auto-accepting connection from "
                 << remote_user_email;
    std::move(callback).Run(Result::OK);
  }
};

std::unique_ptr<QuickDeskConfirmationDialog>
QuickDeskConfirmationDialogFactory::Create() {
  return std::make_unique<QuickDeskConfirmationDialogStub>();
}

}  // namespace remoting
