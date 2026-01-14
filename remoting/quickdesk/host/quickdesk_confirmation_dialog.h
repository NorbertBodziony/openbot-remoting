// Copyright 2014 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef REMOTING_HOST_QUICKDESK_QUICKDESK_CONFIRMATION_DIALOG_H_
#define REMOTING_HOST_QUICKDESK_QUICKDESK_CONFIRMATION_DIALOG_H_

#include <memory>
#include <optional>
#include <string>

#include "base/functional/callback_forward.h"
#include "base/time/time.h"

namespace remoting {

// Interface for a dialog to confirm an QuickDesk session with the user.
// All methods, with the exception of the constructor, are guaranteed to be
// called on the UI thread.
class QuickDeskConfirmationDialog {
 public:
  enum class Result { OK, CANCEL };
  enum class DialogStyle {
    kEnterprise,
    kConsumer,
  };

  typedef base::OnceCallback<void(Result)> ResultCallback;

  virtual ~QuickDeskConfirmationDialog() = default;

  // Shows the dialog. |callback| will be called with the user's selection.
  // |callback| will not be called if the dialog is destroyed.
  virtual void Show(const std::string& remote_user_email,
                    ResultCallback callback) = 0;
};

class QuickDeskConfirmationDialogFactory {
 public:
  explicit QuickDeskConfirmationDialogFactory(
      QuickDeskConfirmationDialog::DialogStyle dialog_style)
      : dialog_style_(dialog_style) {}
  QuickDeskConfirmationDialogFactory(
      QuickDeskConfirmationDialog::DialogStyle dialog_style,
      base::TimeDelta auto_accept_timeout)
      : dialog_style_(dialog_style),
        auto_accept_timeout_(auto_accept_timeout) {}

  QuickDeskConfirmationDialogFactory(const QuickDeskConfirmationDialogFactory&) =
      delete;
  QuickDeskConfirmationDialogFactory& operator=(
      const QuickDeskConfirmationDialogFactory&) = delete;

  virtual ~QuickDeskConfirmationDialogFactory() = default;

  virtual std::unique_ptr<QuickDeskConfirmationDialog> Create();

 private:
  // This field is only used on ChromeOS.
  [[maybe_unused]] QuickDeskConfirmationDialog::DialogStyle dialog_style_ =
      QuickDeskConfirmationDialog::DialogStyle::kConsumer;

  // This field is only used on ChromeOS.
  [[maybe_unused]] base::TimeDelta auto_accept_timeout_;
};

}  // namespace remoting

#endif  // REMOTING_HOST_QUICKDESK_QUICKDESK_CONFIRMATION_DIALOG_H_
