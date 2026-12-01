// Copyright (c) 2011-2015 The Cryptonote developers
// Copyright (c) 2016-2020 The Karbo developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#pragma once

#include <functional>

#include <QFont>
#include <QFrame>
#include <QList>
#include <QTimer>

class QEvent;
class QLabel;
class QMenu;
class QProgressDialog;
class QWidget;

namespace Ui {
class AccountFrame;
}

namespace WalletGui {

class AccountFrame : public QFrame {
  Q_OBJECT
  Q_DISABLE_COPY(AccountFrame)

public:
  AccountFrame(QWidget* _parent);
  ~AccountFrame();

protected:
  bool eventFilter(QObject* _object, QEvent* _event) override;
  void changeEvent(QEvent* _event) override;

private:
  QScopedPointer<Ui::AccountFrame> m_ui;
  QString m_address;
  QString m_accountNumber;
  bool m_accountNumberResolved;
  bool m_accountNumberFetchInProgress;
  QString m_registrationTransactionHash;
  // Set to true the moment the user confirms a registration. Used to hide
  // the Register button immediately so a single click can't be repeated
  // while the registration tx is still unconfirmed (otherwise users send
  // multiple duplicate registration txs in the same block, and only the
  // first one is honored by consensus). Reset on wallet close, on address
  // change, and once a real account number arrives from the daemon.
  bool m_registrationPending;
  QProgressDialog* m_registrationProgressDialog;
  // Large hero font for a real account number, and a smaller one for the status
  // text ("Registration pending..." / "Not registered"), which is far longer and
  // would clip at the hero size. updateAccountNumberDisplay() picks between them.
  QFont m_accountNumberFont;
  QFont m_accountNumberStatusFont;
  QList<QMenu*> m_copyContextMenus;
  QTimer m_balanceRefreshTimer;
  bool m_balanceRefreshedAfterSync = false;

  void applyFramePalette();
  void updateAddressDisplay();
  void updateWalletAddress(const QString& _address);
  void scheduleBalanceRefresh();
  void refreshBalances();
  void setBalances(quint64 _available, quint64 _locked);
  void reset();
  bool isAccountNumberLookupReady() const;
  void refreshAccountNumberAfterSync();
  void fetchAccountNumber(const QString& _address);
  void updateAccountNumberDisplay();
  void accountRegistrationCompleted(int _error, const QString& _errorText, const QString& _transactionHash);
  void showRegistrationProgressDialog(bool _freeRegistration);
  void updateRegistrationProgressText(const QString& _stateText);
  void closeRegistrationProgressDialog();
  void copyTextToClipboard(const QString& _text, QWidget* _anchor);
  // Attach a right-click "Copy" menu to a label. The copied text is resolved
  // lazily by _textProvider on each right-click (address / account number /
  // balance change over the frame's lifetime), and the action is disabled when
  // that text is empty.
  void installCopyContextMenu(QLabel* _label, const QString& _actionText, std::function<QString()> _textProvider);
  QString balanceCopyText(quint64 _amount) const;

  QStringList divideAmount(quint64 _val);

  Q_SLOT void copyAddress();
  Q_SLOT void copyAccountNumber();
  Q_SLOT void showAccountNumberQr();
  Q_SLOT void registerAccountNumber();

};

}
