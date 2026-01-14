// Copyright 2014 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef REMOTING_HOST_QUICKDESK_QUICKDESK_CONFIRMATION_DIALOG_PROXY_H_
#define REMOTING_HOST_QUICKDESK_QUICKDESK_CONFIRMATION_DIALOG_PROXY_H_

#include "base/functional/callback.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/task/single_thread_task_runner.h"
#include "remoting/quickdesk/host/quickdesk_confirmation_dialog.h"

namespace remoting {

// A helper class to use an QuickDeskConfirmationDialog from a non-UI thread.
class QuickDeskConfirmationDialogProxy : public QuickDeskConfirmationDialog {
 public:
  // |ui_task_runner| must be the UI thread. It will be used to call into the
  // wrapped dialog.
  // |dialog| is the dialog being wrapped.
  QuickDeskConfirmationDialogProxy(
      scoped_refptr<base::SingleThreadTaskRunner> ui_task_runner,
      std::unique_ptr<QuickDeskConfirmationDialog> dialog);

  QuickDeskConfirmationDialogProxy(const QuickDeskConfirmationDialogProxy&) = delete;
  QuickDeskConfirmationDialogProxy& operator=(const QuickDeskConfirmationDialogProxy&) =
      delete;

  ~QuickDeskConfirmationDialogProxy() override;

  // QuickDeskConfirmationDialog implementation.
  void Show(const std::string& remote_user_email,
            QuickDeskConfirmationDialog::ResultCallback callback) override;

 private:
  class Core;

  void ReportResult(QuickDeskConfirmationDialog::Result result);

  std::unique_ptr<Core> core_;
  QuickDeskConfirmationDialog::ResultCallback callback_;
  base::WeakPtrFactory<QuickDeskConfirmationDialogProxy> weak_factory_{this};
};

}  // namespace remoting

#endif  // REMOTING_HOST_QUICKDESK_QUICKDESK_CONFIRMATION_DIALOG_PROXY_H_
