// Copyright (c) 2011-2016 The Cryptonote developers
// Copyright (c) 2015-2016 XDN developers
// Copyright (c) 2016-2021 The Karbo developers
// Copyright (c) 2026 The Discrete developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#pragma once

#include <QFrame>

#include <memory>

#include <IWallet.h>
#include <IWalletLegacy.h>
#include "SendGlassFrame.h"

namespace Ui {
  class SendFrame;
}

namespace WalletGui {

class TransferFrame;
enum class SendPreflightResult;

class SendFrame : public QFrame {
  Q_OBJECT
  Q_DISABLE_COPY(SendFrame)

public:
  SendFrame(QWidget* _parent);
  ~SendFrame();

  void setAddress(const QString& _address);
  Q_SLOT void parsePaymentRequest(QString _request);
  Q_SLOT void openUriClicked();

private:
  QScopedPointer<Ui::SendFrame> m_ui;
  QList<TransferFrame*> m_transfers;
  SendGlassFrame* m_glassFrame;

  struct PendingSend;

  std::shared_ptr<const PendingSend> m_pendingSend;

  void setPendingSend(std::shared_ptr<const PendingSend> _request);
  void finishPreflight(const std::shared_ptr<const PendingSend>& _request,
                       SendPreflightResult _result);
  void confirmSend(const std::shared_ptr<const PendingSend>& _request);
  void finishSend(const std::shared_ptr<const PendingSend>& _request,
                  const QString& _rawTransaction, const QString& _error);
  void showSendError(const QString& _error);
  void showWalletBusy();
  void walletActualBalanceUpdated(quint64 _balance);
  void walletSynchronized(int _error, const QString& _error_text);
  void walletSynchronizationInProgress(quint64 _current, quint64 _total);
  void refreshMinimumFee();
  quint64 getFee();
  void reset();

  Q_SLOT void addRecipientClicked();
  Q_SLOT void clearAllClicked();
  Q_SLOT void sendClicked();
  Q_SLOT void advancedClicked(bool _show);
  Q_SLOT void dontRelayToggled(bool _dontRelay);

Q_SIGNALS:
  void uriOpenSignal();

};

}
