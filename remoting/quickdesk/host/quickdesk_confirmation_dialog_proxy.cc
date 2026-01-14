// Copyright 2014 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "remoting/quickdesk/host/quickdesk_confirmation_dialog_proxy.h"

#include <memory>
#include <utility>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/task/single_thread_task_runner.h"

namespace remoting {

class QuickDeskConfirmationDialogProxy::Core {
 public:
  Core(scoped_refptr<base::SingleThreadTaskRunner> ui_task_runner,
       scoped_refptr<base::SingleThreadTaskRunner> caller_task_runner,
       base::WeakPtr<QuickDeskConfirmationDialogProxy> parent,
       std::unique_ptr<QuickDeskConfirmationDialog> dialog);

  Core(const Core&) = delete;
  Core& operator=(const Core&) = delete;

  ~Core();

  // Shows the wrapped dialog. Must be called on the UI thread.
  void Show(const std::string& remote_user_email);

  scoped_refptr<base::SingleThreadTaskRunner> ui_task_runner() {
    return ui_task_runner_;
  }

  scoped_refptr<base::SingleThreadTaskRunner> caller_task_runner() {
    return caller_task_runner_;
  }

 private:
  // Reports the dialog result on the caller's thread.
  void ReportResult(QuickDeskConfirmationDialog::Result result);

  scoped_refptr<base::SingleThreadTaskRunner> ui_task_runner_;
  scoped_refptr<base::SingleThreadTaskRunner> caller_task_runner_;
  base::WeakPtr<QuickDeskConfirmationDialogProxy> parent_;
  std::unique_ptr<QuickDeskConfirmationDialog> dialog_;
};

QuickDeskConfirmationDialogProxy::Core::Core(
    scoped_refptr<base::SingleThreadTaskRunner> ui_task_runner,
    scoped_refptr<base::SingleThreadTaskRunner> caller_task_runner,
    base::WeakPtr<QuickDeskConfirmationDialogProxy> parent,
    std::unique_ptr<QuickDeskConfirmationDialog> dialog)
    : ui_task_runner_(ui_task_runner),
      caller_task_runner_(caller_task_runner),
      parent_(parent),
      dialog_(std::move(dialog)) {}

QuickDeskConfirmationDialogProxy::Core::~Core() {
  DCHECK(ui_task_runner_->BelongsToCurrentThread());
}

void QuickDeskConfirmationDialogProxy::Core::Show(
    const std::string& remote_user_email) {
  DCHECK(ui_task_runner_->BelongsToCurrentThread());

  dialog_->Show(
      remote_user_email,
      base::BindOnce(&QuickDeskConfirmationDialogProxy::Core::ReportResult,
                     base::Unretained(this)));
}

void QuickDeskConfirmationDialogProxy::Core::ReportResult(
    QuickDeskConfirmationDialog::Result result) {
  DCHECK(ui_task_runner_->BelongsToCurrentThread());
  caller_task_runner_->PostTask(
      FROM_HERE, base::BindOnce(&QuickDeskConfirmationDialogProxy::ReportResult,
                                parent_, result));
}

QuickDeskConfirmationDialogProxy::QuickDeskConfirmationDialogProxy(
    scoped_refptr<base::SingleThreadTaskRunner> ui_task_runner,
    std::unique_ptr<QuickDeskConfirmationDialog> dialog) {
  core_ = std::make_unique<Core>(
      ui_task_runner, base::SingleThreadTaskRunner::GetCurrentDefault(),
      weak_factory_.GetWeakPtr(), std::move(dialog));
}

QuickDeskConfirmationDialogProxy::~QuickDeskConfirmationDialogProxy() {
  DCHECK(core_->caller_task_runner()->BelongsToCurrentThread());

  auto ui_task_runner = core_->ui_task_runner();
  ui_task_runner->DeleteSoon(FROM_HERE, core_.release());
}

void QuickDeskConfirmationDialogProxy::Show(
    const std::string& remote_user_email,
    QuickDeskConfirmationDialog::ResultCallback callback) {
  DCHECK(core_->caller_task_runner()->BelongsToCurrentThread());

  callback_ = std::move(callback);
  core_->ui_task_runner()->PostTask(
      FROM_HERE, base::BindOnce(&Core::Show, base::Unretained(core_.get()),
                                remote_user_email));
}

void QuickDeskConfirmationDialogProxy::ReportResult(
    QuickDeskConfirmationDialog::Result result) {
  DCHECK(core_->caller_task_runner()->BelongsToCurrentThread());
  std::move(callback_).Run(result);
}

}  // namespace remoting
