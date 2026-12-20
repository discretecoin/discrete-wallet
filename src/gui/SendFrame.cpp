// Copyright (c) 2011-2015 The Cryptonote developers
// Copyright (c) 2015-2016 XDN developers
// Copyright (c) 2016-2021 The Karbo developers
// Copyright (c) 2026 The Discrete developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <QRegularExpressionValidator>
#include <QRegularExpression>
#include <QInputDialog>
#include <QIcon>
#include <QMessageBox>
#include <QUrlQuery>
#include <QTime>
#include <QUrl>

#include <limits>
#include <utility>

#include "CryptoNoteCore/CryptoNoteFormatUtils.h"
#include "AddressBookModel.h"
#include "CurrencyAdapter.h"
#include "MainWindow.h"
#include "NodeAdapter.h"
#include "SendFrame.h"
#include "TransferFrame.h"
#include "WalletAdapter.h"
#include "Common/SecureMemory.h"
#include "WalletEvents.h"
#include "Settings.h"
#include "OpenUriDialog.h"
#include "ConfirmSendDialog.h"
#include "ExportRawTxDialog.h"
#include "PasswordDialog.h"
#include <CryptoNoteConfig.h>

#include "ui_sendframe.h"

namespace WalletGui {

struct SendFrame::PendingSend {
  std::vector<CryptoNote::WalletLegacyTransfer> transfers;
  std::vector<std::pair<QString, QString>> addressBookEntries;
  quint64 amount = 0;
  quint64 fee = 0;
  bool manualFee = false;
  bool prepareOnly = false;
};

SendFrame::SendFrame(QWidget* _parent) : QFrame(_parent), m_ui(new Ui::SendFrame), m_glassFrame(new SendGlassFrame(nullptr))
{
  m_ui->setupUi(this);
  m_glassFrame->setObjectName("m_sendGlassFrame");
  clearAllClicked();

  connect(&WalletAdapter::instance(), &WalletAdapter::walletActualBalanceUpdatedSignal, this, &SendFrame::walletActualBalanceUpdated,
    Qt::QueuedConnection);
  connect(&WalletAdapter::instance(), &WalletAdapter::walletCloseCompletedSignal, this, &SendFrame::reset);
  connect(&WalletAdapter::instance(), &WalletAdapter::walletSynchronizationCompletedSignal, this, &SendFrame::walletSynchronized,
    Qt::QueuedConnection);
  connect(&WalletAdapter::instance(), &WalletAdapter::walletSynchronizationProgressUpdatedSignal,
    this, &SendFrame::walletSynchronizationInProgress, Qt::QueuedConnection);

  m_ui->m_feeCurrencyLabel->setText(CurrencyAdapter::instance().getCurrencyTicker().toUpper());
  m_ui->m_remote_label->hide();
  connect(&NodeAdapter::instance(), &NodeAdapter::nodeStatusUpdatedSignal,
          this, &SendFrame::refreshMinimumFee);
  refreshMinimumFee();

  QString connection = Settings::instance().getConnection();
  if(connection.compare("remote") == 0) {
    m_ui->m_remote_label->setText(tr("Remote mode"));
    m_ui->m_remote_label->show();
  }
  m_ui->m_advancedWidget->hide();
}

SendFrame::~SendFrame() {
  m_transfers.clear();
  m_glassFrame->deleteLater();
}

void SendFrame::walletSynchronized(int _error, const QString& _error_text) {
  m_ui->m_sendButton->setEnabled(!m_pendingSend);
  m_glassFrame->remove();
}

void SendFrame::walletSynchronizationInProgress(quint64 _current, quint64 _total) {
  if (!NodeAdapter::instance().isOffline()) {
    m_glassFrame->install(this);
    m_glassFrame->updateSynchronizationState(_current, _total);
  }
}

void SendFrame::setAddress(const QString& _address) {
  if (m_pendingSend) {
    showWalletBusy();
    return;
  }
  Q_FOREACH (TransferFrame* transfer, m_transfers) {
    if (transfer->getAddress().isEmpty()) {
      transfer->setAddress(_address);
      return;
    }
  }

  addRecipientClicked();
  m_transfers.last()->setAddress(_address);
}

void SendFrame::addRecipientClicked() {
  TransferFrame* newTransfer = new TransferFrame(m_ui->m_transfersScrollarea);
  m_ui->m_send_frame_layout->insertWidget(m_transfers.size(), newTransfer);
  m_transfers.append(newTransfer);
  if (m_transfers.size() == 1) {
    newTransfer->disableRemoveButton(true);
  } else {
    m_transfers[0]->disableRemoveButton(false);
  }

  connect(newTransfer, &TransferFrame::destroyed, [this](QObject* _obj) {
    m_transfers.removeOne(static_cast<TransferFrame*>(_obj));
    if (m_transfers.size() == 1) {
      m_transfers[0]->disableRemoveButton(true);
    }
  });
}

void SendFrame::refreshMinimumFee() {
  const quint64 minimum = NodeAdapter::instance().getMinimalFee();
  if (minimum != 0) {
    m_ui->m_feeSpin->setMinimum(CurrencyAdapter::instance().formatAmount(minimum).toDouble());
  }
}

void SendFrame::clearAllClicked() {
  Q_FOREACH (TransferFrame* transfer, m_transfers) {
    transfer->close();
  }
  m_transfers.clear();
  addRecipientClicked();
}

void SendFrame::reset() {
  setPendingSend(nullptr);
}

void SendFrame::openUriClicked() {
  if (m_pendingSend) {
    showWalletBusy();
    return;
  }
  OpenUriDialog dlg(&MainWindow::instance());
  if (dlg.exec() == QDialog::Accepted && !m_pendingSend) {
    QString uri = dlg.getURI();
    if (uri.isEmpty()) {
      return;
    }
    SendFrame::parsePaymentRequest(uri);
    Q_EMIT uriOpenSignal();
  }
}

void SendFrame::parsePaymentRequest(QString _request) {
  if (m_pendingSend) {
    showWalletBusy();
    return;
  }
  MainWindow::instance().showNormal();
  _request = _request.trimmed();
  if (_request.startsWith("discrete://", Qt::CaseInsensitive)) {
    _request.replace(0, 11, "discrete:");
  }
  if (!_request.startsWith("discrete:", Qt::CaseInsensitive)) {
    QCoreApplication::postEvent(&MainWindow::instance(), new ShowMessageEvent(tr("Payment request should start with discrete:"), QtCriticalMsg));
    return;
  }

  _request.remove(0, 9);
  const qsizetype querySeparator = _request.indexOf('?');
  const QString address = (querySeparator < 0 ? _request : _request.left(querySeparator)).trimmed();

  if (!CurrencyAdapter::instance().validateAddress(address)) {
    QCoreApplication::postEvent(
      &MainWindow::instance(),
      new ShowMessageEvent(tr("Invalid recipient address"), QtCriticalMsg));
    return;
  }

  const QString queryString = querySeparator < 0 ? QString() : _request.mid(querySeparator + 1);
  const QUrlQuery uriQuery(queryString);
  const bool hasAmount = uriQuery.hasQueryItem("amount");
  const QString amountText = uriQuery.queryItemValue("amount", QUrl::FullyDecoded).trimmed();
  quint64 amount = 0;
  if (hasAmount) {
    const quintptr decimalPlaces = CurrencyAdapter::instance().getNumberOfDecimalPlaces();
    const QString amountPattern = decimalPlaces == 0 ?
      QStringLiteral("^[0-9]+$") :
      QStringLiteral("^[0-9]+(?:\\.[0-9]{1,%1})?$").arg(decimalPlaces);
    const bool hasValidFormat = QRegularExpression(amountPattern).match(amountText).hasMatch();
    amount = CurrencyAdapter::instance().parseAmount(amountText);
    const bool isZeroAmount = QRegularExpression(
      QStringLiteral("^0+(?:\\.0+)?$")).match(amountText).hasMatch();
    if (!hasValidFormat || (amount == 0 && !isZeroAmount)) {
      QCoreApplication::postEvent(
        &MainWindow::instance(),
        new ShowMessageEvent(tr("Invalid payment request amount"), QtCriticalMsg));
      return;
    }

    if (amount > m_transfers.at(0)->getMaximumAmount()) {
      QCoreApplication::postEvent(
        &MainWindow::instance(),
        new ShowMessageEvent(tr("Payment request amount exceeds the wallet limit"), QtCriticalMsg));
      return;
    }
  }

  const QString label = uriQuery.queryItemValue("label", QUrl::FullyDecoded);

  // Apply a valid request to a clean form. Otherwise omitted amount/label
  // fields could silently retain values from a previous draft or URI.
  bool hasExistingDraft = m_transfers.size() > 1;
  Q_FOREACH (TransferFrame* transfer, m_transfers) {
    hasExistingDraft = hasExistingDraft || !transfer->getAddress().isEmpty() ||
      transfer->getAmount() != 0 || !transfer->getLabel().isEmpty();
  }
  if (hasExistingDraft && QMessageBox::question(
        &MainWindow::instance(), tr("Replace payment draft?"),
        tr("Opening this payment request will replace the current Send form."),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
    return;
  }

  clearAllClicked();
  m_transfers.at(0)->setAddress(address);
  if (amount != 0) {
    m_transfers.at(0)->setAmount(amount);
  }

  if (!label.isEmpty()) {
    m_transfers.at(0)->setLabel(label);
  }
}

void SendFrame::sendClicked() {
  if (m_pendingSend) {
    return;
  }

  auto request = std::make_shared<PendingSend>();
  request->fee = getFee();
  request->manualFee = m_ui->m_manualFeeCheckBox->isChecked();
  request->prepareOnly = m_ui->dontRelayCheckBox->isChecked();

  for (const TransferFrame* transfer : m_transfers) {
    const QString address = transfer->getAddress();
    if (!CurrencyAdapter::instance().validateAddress(address)) {
      showSendError(tr("Invalid recipient address or account number"));
      return;
    }

    // Account numbers may only be resolved by a trusted node. The wallet
    // independently checks trust again when it resolves the recipient.
    if (CurrencyAdapter::instance().isAccountNumber(address) &&
        !NodeAdapter::instance().isTrustedResolver()) {
      showSendError(tr("The connected node is not marked as trusted, so account numbers cannot "
                       "be resolved. Mark it trusted in Connection settings if you trust its "
                       "operator, or paste the recipient's full address instead."));
      return;
    }

    const quint64 amount = CurrencyAdapter::instance().parseAmount(transfer->getAmountString());
    if (amount == 0) {
      showSendError(tr("Invalid amount"));
      return;
    }
    if (amount > std::numeric_limits<quint64>::max() - request->amount) {
      QMessageBox::critical(this, tr("Invalid amount"), tr("The total amount is too large."),
                            QMessageBox::Ok);
      return;
    }
    request->amount += amount;
    CryptoNote::WalletLegacyTransfer walletTransfer;
    walletTransfer.address = address.toStdString();
    walletTransfer.amount = amount;
    request->transfers.push_back(std::move(walletTransfer));

    const QString label = transfer->getLabel();
    if (!label.isEmpty()) {
      request->addressBookEntries.emplace_back(label, address);
    }
  }

  setPendingSend(request);
  if (!WalletAdapter::instance().requestSendPreflight(
          request->fee, request->manualFee, request->amount, this,
          [this, request](SendPreflightResult result) { finishPreflight(request, result); })) {
    setPendingSend(nullptr);
    showWalletBusy();
  }
}

void SendFrame::setPendingSend(std::shared_ptr<const PendingSend> _request) {
  m_pendingSend = std::move(_request);
  const bool editable = !m_pendingSend;
  m_ui->m_sendButton->setEnabled(editable);
  m_ui->m_transfersScrollarea->setEnabled(editable);
  m_ui->m_advancedWidget->setEnabled(editable);
  m_ui->m_clearAllButton->setEnabled(editable);
  m_ui->m_addRecipientButton->setEnabled(editable);
}

void SendFrame::finishPreflight(const std::shared_ptr<const PendingSend>& _request,
                                SendPreflightResult _result) {
  if (m_pendingSend != _request) {
    return;
  }

  if (_result == SendPreflightResult::InsufficientAvailableBalance) {
    showSendError(tr("Insufficient available balance. Funds shown as Locked cannot be spent until they are confirmed and mature."));
    setPendingSend(nullptr);
    return;
  }

  for (const auto& entry : _request->addressBookEntries) {
    AddressBookModel::instance().addAddress(entry.first, entry.second);
  }

  if (_result == SendPreflightResult::IncorrectFee) {
    showSendError(tr("Incorrect fee value"));
    setPendingSend(nullptr);
    return;
  }
  if (_result == SendPreflightResult::InsufficientAmountAndFee) {
    QMessageBox::critical(this, tr("Insufficient available balance"),
      tr("Available balance is insufficient to cover the amount and fee. Funds shown as Locked cannot be spent until they are confirmed and mature."), QMessageBox::Ok);
    if (m_pendingSend == _request) {
      setPendingSend(nullptr);
    }
    return;
  }

  QString password;
  const bool encrypted = Settings::instance().isEncrypted();
  if (encrypted) {
    PasswordDialog passwordDialog(false, this);
    if (passwordDialog.exec() != QDialog::Accepted || m_pendingSend != _request) {
      if (m_pendingSend == _request) {
        setPendingSend(nullptr);
      }
      return;
    }
    password = passwordDialog.getPassword();
  }
  if (!WalletAdapter::instance().requestSendPasswordCheck(
          std::move(password), this, [this, _request, encrypted](bool valid) {
            if (m_pendingSend != _request) {
              return;
            }
            if (valid) {
              confirmSend(_request);
              return;
            }
            if (encrypted) {
              QMessageBox::critical(this, tr("Incorrect password"), tr("Wrong password."),
                                    QMessageBox::Ok);
            }
            if (m_pendingSend == _request) {
              setPendingSend(nullptr);
            }
          })) {
    showWalletBusy();
    setPendingSend(nullptr);
  }
}

void SendFrame::confirmSend(const std::shared_ptr<const PendingSend>& _request) {
  ConfirmSendDialog dialog(&MainWindow::instance());
  dialog.showPasymentDetails(_request->amount);
  if (dialog.exec() != QDialog::Accepted || m_pendingSend != _request ||
      !WalletAdapter::instance().isOpen()) {
    if (m_pendingSend == _request) {
      setPendingSend(nullptr);
    }
    return;
  }

  CryptoPQ::SeedMaster protectedSeed{};
  Tools::SecretLock scrubProtectedSeed(protectedSeed.data(), protectedSeed.size());
  const bool protectedSpending = WalletAdapter::instance().isYubiKeyProtected();
  if (protectedSpending) {
    QString unlockError;
    if (!WalletAdapter::instance().unlockYubiKeySeed(
            MainWindow::instance().winId(), protectedSeed, unlockError)) {
      if (m_pendingSend == _request) {
        showSendError(unlockError);
        setPendingSend(nullptr);
      }
      return;
    }
  }
  if (m_pendingSend != _request) {
    return;
  }
  if (!WalletAdapter::instance().isOpen()) {
    setPendingSend(nullptr);
    return;
  }

  if (!WalletAdapter::instance().requestSend(
          _request->transfers, _request->fee, _request->prepareOnly,
          protectedSpending ? &protectedSeed : nullptr, this,
          [this, _request](QString raw, QString error) { finishSend(_request, raw, error); })) {
    showWalletBusy();
    setPendingSend(nullptr);
  }
}

void SendFrame::finishSend(const std::shared_ptr<const PendingSend>& _request,
                           const QString& _rawTransaction, const QString& _error) {
  if (m_pendingSend != _request) {
    return;
  }

  if (!_error.isEmpty()) {
    showSendError(_error);
  } else if (_request->prepareOnly) {
    if (_rawTransaction.isEmpty()) {
      showSendError(tr("Failed to prepare transaction."));
    } else {
      ExportRawTransactionDialog dialog(&MainWindow::instance());
      dialog.setTransaction(_rawTransaction);
      dialog.exec();
    }
  } else {
    clearAllClicked();
  }
  if (m_pendingSend == _request) {
    setPendingSend(nullptr);
  }
}

void SendFrame::showSendError(const QString& _error) {
  QCoreApplication::postEvent(&MainWindow::instance(), new ShowMessageEvent(_error, QtCriticalMsg));
}

void SendFrame::showWalletBusy() {
  showSendError(tr("The wallet is busy. Wait for the current operation to finish."));
}

void SendFrame::dontRelayToggled(bool _dontRelay) {
  if (_dontRelay) {
    m_ui->m_sendButton->setText(tr("Prepare"));
    m_ui->m_sendButton->setIcon(QIcon(":/icons/save"));
  } else {
    m_ui->m_sendButton->setText(tr("Send"));
    m_ui->m_sendButton->setIcon(QIcon(":/icons/btn-send"));
  }
}

quint64 SendFrame::getFee() {
  if (m_ui->m_manualFeeCheckBox->isChecked()) {
     return CurrencyAdapter::instance().parseAmount(m_ui->m_feeSpin->cleanText());
  }

  // Zero lets the wallet compute the exact size-based PQ fee floor.
  return 0;
}

void SendFrame::walletActualBalanceUpdated(quint64 _balance) {
  Q_UNUSED(_balance);
}

void SendFrame::advancedClicked(bool _show) {
  if (_show) {
    m_ui->m_advancedWidget->show();
  } else {
    m_ui->m_advancedWidget->hide();
  }
}

}
