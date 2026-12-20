// Copyright (c) 2011-2015 The Cryptonote developers
// Copyright (c) 2015 XDN developers
// Copyright (c) 2016-2026 The Karbovanets developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <QApplication>
#include <QClipboard>
#include <QPointer>
#include <QRegularExpression>

#include "TransferFrame.h"
#include "AddressBookDialog.h"
#include "MainWindow.h"
#include "CurrencyAdapter.h"
#include "NodeAdapter.h"
#include "AccountNumber.h"
#include "PqAddress.h"
#include "Common/StringTools.h"

#include "ui_transferframe.h"

namespace WalletGui {

Q_DECL_CONSTEXPR quint32 ADDRESS_INPUT_INTERVAL = 1500;

TransferFrame::TransferFrame(QWidget* _parent) : QFrame(_parent), m_ui(new Ui::TransferFrame), m_accountNumberInputTimer(-1) {
  m_ui->setupUi(this);
  connect(m_ui->m_addressEdit, &QLineEdit::textChanged, this,
          [this] { ++m_addressRevision; });
  setAttribute(Qt::WA_DeleteOnClose);
  m_ui->m_amountCurrencyLabel->setText(CurrencyAdapter::instance().getCurrencyTicker().toUpper());
}

TransferFrame::~TransferFrame() {
}

QString TransferFrame::getAddress() const {
  QString address = m_ui->m_addressEdit->text().trimmed();
    if (address.contains('<')) {
      int startPos = address.indexOf('<');
      int endPos = address.indexOf('>');
      address = address.mid(startPos + 1, endPos - startPos - 1);
    }
  return address;
}

QString TransferFrame::getLabel() const {
  return m_ui->m_labelEdit->text().trimmed();
}

qreal TransferFrame::getAmount() const {
  return m_ui->m_amountSpin->value();
}

QString TransferFrame::getAmountString() const {
  return m_ui->m_amountSpin->cleanText();
}

quint64 TransferFrame::getMaximumAmount() const {
  const int decimalPlaces = static_cast<int>(
    CurrencyAdapter::instance().getNumberOfDecimalPlaces());
  return CurrencyAdapter::instance().parseAmount(
    QString::number(m_ui->m_amountSpin->maximum(), 'f', decimalPlaces));
}

void TransferFrame::disableRemoveButton(bool _disable) {
  m_ui->m_removeButton->setDisabled(_disable);
}

void TransferFrame::addressBookClicked() {
  AddressBookDialog dlg(&MainWindow::instance());
  if(dlg.exec() == QDialog::Accepted) {
    m_ui->m_addressEdit->setText(dlg.getAddress());
  }
}

void TransferFrame::timerEvent(QTimerEvent* _event) {
  if (_event->timerId() == m_accountNumberInputTimer) {
    resolveAccountNumber(m_ui->m_addressEdit->text().trimmed());
    killTimer(m_accountNumberInputTimer);
    m_accountNumberInputTimer = -1;
    return;
  }

  QFrame::timerEvent(_event);
}

void TransferFrame::addressEdited(const QString& _text) {
  m_ui->m_addressStatusLabel->hide();
  if (looksLikeAccountNumber(_text.trimmed())) {
    if (m_accountNumberInputTimer != -1) {
      killTimer(m_accountNumberInputTimer);
    }
    m_accountNumberInputTimer = startTimer(ADDRESS_INPUT_INTERVAL);
  }
}

void TransferFrame::pasteClicked() {
  QString text = QApplication::clipboard()->text();
  m_ui->m_addressEdit->setText(text);
  addressEdited(text);
}

void TransferFrame::amountValueChange() {
  Q_EMIT amountValueChangedSignal();
}

bool TransferFrame::looksLikeAccountNumber(const QString& _text) {
  // H-I-A-C (base account) or H-I-A-T-C (deposit subaddress).
  static QRegularExpression re("^\\d+-\\d+(-\\d+)?-[0-9A-Za-z]$");
  return re.match(_text).hasMatch();
}

void TransferFrame::resolveAccountNumber(const QString& _input) {
  // Say this before looking anything up. The lookup itself would succeed and
  // report "found" against any node, but the send would then be refused, and a
  // green tick followed by a rejection is worse than no tick: it reads as though
  // the number were fine and something else went wrong. The wallet will not take
  // recipient keys from a node the user has not trusted, so neither will this.
  if (!NodeAdapter::instance().isTrustedResolver()) {
    m_ui->m_addressStatusLabel->setStyleSheet(QStringLiteral("color:#D96A73;"));
    m_ui->m_addressStatusLabel->setText(
      tr("This node is not marked trusted, so account numbers cannot be looked up. "
         "Mark it trusted in connection settings, or paste the full address."));
    m_ui->m_addressStatusLabel->show();
    return;
  }

  CryptoNote::AccountNumber acct;
  uint32_t subaddrIndex = 0;
  bool isHitc = CryptoNote::AccountNumber::fromStringWithIndex(_input.toStdString(), acct, subaddrIndex);
  if (!isHitc && !CryptoNote::AccountNumber::fromString(_input.toStdString(), acct)) {
    m_ui->m_addressStatusLabel->setStyleSheet(QStringLiteral("color:#D96A73;"));
    m_ui->m_addressStatusLabel->setText(tr("Invalid account number"));
    m_ui->m_addressStatusLabel->show();
    return;
  }

  // Just confirm the account number resolves on chain; don't rewrite the field.
  // The full recipient keys are ~5000 characters — expanding them into the
  // input is unreadable, and unnecessary: the send path resolves the account
  // number again to the real keys (see WalletLegacy::sendTransaction /
  // PqRecipient), and validateAddress() accepts account numbers directly. So
  // the H-I-A-C / H-I-A-T-C string stays in the field and is sent as-is.
  const auto found = std::make_shared<bool>(false);
  const auto viewPubHex = std::make_shared<std::string>();
  const auto spendPubHex = std::make_shared<std::string>();
  const QPointer<TransferFrame> receiver(this);
  const quint64 revision = m_addressRevision;

  NodeAdapter::instance().resolvePqAccount(
      acct.blockHeight, acct.txIndex, *found, *viewPubHex, *spendPubHex,
      [receiver, revision, _input, found, viewPubHex, spendPubHex](std::error_code ec) {
        if (!receiver || receiver->m_addressRevision != revision ||
            receiver->m_ui->m_addressEdit->text().trimmed() != _input ||
            ec == std::errc::operation_canceled) {
          return;
        }
        auto* label = receiver->m_ui->m_addressStatusLabel;
        if (!ec && *found) {
          label->setStyleSheet(QStringLiteral("color:#5FE29F;"));
          label->setText(tr("Account number found"));
        } else {
          label->setStyleSheet(QStringLiteral("color:#D96A73;"));
          label->setText(tr("Account number not found"));
        }
        label->show();
      });
}

void TransferFrame::setAddress(QString _address) {
  m_ui->m_addressEdit->setText(_address);
}

void TransferFrame::setLabel(QString _label) {
  m_ui->m_labelEdit->setText(_label);
}

void TransferFrame::setAmount(quint64 _amount) {
  m_ui->m_amountSpin->setValue(CurrencyAdapter::instance().formatAmount(_amount).toDouble());
}

}
