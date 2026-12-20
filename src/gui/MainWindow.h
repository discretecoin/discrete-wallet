// Copyright (c) 2011-2016 The Cryptonote developers
// Copyright (c) 2015-2016 XDN developers
// Copyright (c) 2016-2026 The Karbo developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#pragma once

#include <QLocale>
#include <QTranslator>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QMainWindow>
#include <QSystemTrayIcon>
#include <QTimer>
#include "CommandLineParser.h"
#include "ITransfersContainer.h"
#include "PaymentServer.h"

class QActionGroup;
class QProgressDialog;
class QToolButton;

namespace Ui {
class MainWindow;
}

namespace WalletGui {

class MainWindow : public QMainWindow {
  Q_OBJECT
  Q_DISABLE_COPY(MainWindow)

public:
  static MainWindow& instance();
  void scrollToTransaction(const QModelIndex& _index);
  void handlePaymentRequest(QString _request);
  void isTrackingMode();
  void checkTrackingMode();
  void quit();

protected:
  void closeEvent(QCloseEvent* _event) Q_DECL_OVERRIDE;
  bool event(QEvent* _event) Q_DECL_OVERRIDE;
  void changeEvent(QEvent* _event) Q_DECL_OVERRIDE;

protected slots:
  void slotLanguageChanged(QAction* action);

private slots:
  void createLanguageMenu(void);

private:
  PaymentServer* paymentServer;

  QScopedPointer<Ui::MainWindow> m_ui;
  QProgressBar* m_syncProgressBar;
  QProgressDialog* m_rebuildProgressDialog;
  QLabel* m_syncStatusLabel;
  QPushButton* m_connectionStateIconLabel;
  QLabel* m_encryptionStateIconLabel;
  QLabel* m_synchronizationStateIconLabel;
  QLabel* m_trackingModeIconLabel;
  QLabel* m_yubiKeyModeIconLabel;
  QLabel* m_remoteModeIconLabel;
  QLabel* m_finalityWarningLabel;
  QSystemTrayIcon* m_trayIcon;
  QActionGroup* m_tabActionGroup;
  QWidget* m_sidebar;
  QList<QToolButton*> m_navButtons;
  QAction* toggleHideAction;
  bool m_isAboutToQuit;
  QList<QAction*> recentFileActionList;
  const int maxRecentFiles;
  const uint32_t maxProgressBar;

  QTranslator m_translator; // contains the translations for this application
  QTranslator m_translatorQt; // contains the translations for qt
  QString m_currLang; // contains the currently loaded language
  QString m_langPath; // Path of language files. This is always fixed to /languages.

  static MainWindow* m_instance;

  QMenu *trayIconMenu;

  QString m_statusBarText;
  QString m_pendingPaymentRequest;

  MainWindow();
  ~MainWindow();

  void connectToSignals();
  void initUi();
  void buildSidebar();
  void setMainWindowTitle();
  void createTrayIcon();
  void createTrayIconMenu();
  void loadLanguage(const QString& rLanguage);
  void minimizeToTray(bool _on);
  void setStatusBarText(const QString& _text);
  void showMessage(const QString& _text, QtMsgType _type);
  void askForWalletPassword(bool _error);
  bool confirmWithPassword(QString* _verifiedPassword = nullptr);
  void handleYubiKeyBypassFiles();
  void encryptedFlagChanged(bool _encrypted);
  void peerCountUpdated(quint64 _peer_count);
  void finalityForkStateChanged(bool _active);
  void walletSynchronizationInProgress(uint32_t _current, uint32_t _total);
  void walletSynchronized(int _error, const QString& _error_text);
  void walletOpened(bool _error, const QString& _error_text);
  void walletClosed();
  void walletRebuildCompleted(int _error, const QString& _error_text);
  void startWalletRebuild(bool _destructive,
                          quint32 _pqLegacyScanWindow = 0);
  void showPqConsolidationSuggestion(
      quint64 _availableInputs, quint64 _selectedInputs,
      quint64 _resultingOutputs, quint64 _fee,
      bool _automatic, bool _requiresHardwareAuthorization);
  void showPqConsolidationResult(
      bool _relayed, const QString& _message,
      const QString& _transactionHash, quint64 _selectedInputs,
      quint64 _resultingOutputs, quint64 _fee, bool _automatic);
  void updateWalletAddress(const QString& _address);
  void reset();
  void onUriOpenSignal();
  void adjustForCurrentFile(const QString& filePath);
  void updateRecentActionList();
  void payTo(const QModelIndex& _index);

  Q_SLOT void createWallet();
  Q_SLOT void openWallet();
  bool checkWalletIdle();
  Q_SLOT bool closeWallet();
  Q_SLOT void importKey();
  Q_SLOT void backupWallet();
  Q_SLOT void rescanWallet();
  Q_SLOT void resetWallet();
  Q_SLOT void encryptWallet();
  Q_SLOT void enableYubiKeyProtection();
  Q_SLOT void addYubiKeyProtectionKey();
  Q_SLOT void aboutQt();
  Q_SLOT void about();
  Q_SLOT void setStartOnLogin(bool _on);
  Q_SLOT void setMinimizeToTray(bool _on);
  Q_SLOT void setMiningOnLaunch(bool _on);
  Q_SLOT void setCloseToTray(bool _on);
  Q_SLOT void hideEverythingOnLocked(bool _on);
  Q_SLOT void setAutoConsolidation(bool _on);
  Q_SLOT void showPrivateKeys();
  Q_SLOT void DisplayCmdLineHelp();
  Q_SLOT void openConnectionSettings();
  Q_SLOT void exportTrackingKey();
  Q_SLOT void importTrackingKey();
  Q_SLOT void signMessage();
  Q_SLOT void verifyMessage();
  Q_SLOT void openRecent();
  Q_SLOT void showStatusInfo();
  Q_SLOT void openLogFile();
  Q_SLOT void toggleHidden();
  Q_SLOT void showNormalIfMinimized(bool fToggleHidden = false);
  Q_SLOT void showMnemonicSeed();
  Q_SLOT void restoreFromMnemonicSeed();
  Q_SLOT void lockWalletWithPassword();
  Q_SLOT void openWalletRpcSettings();

  bool isObscured(QWidget *w);
  bool checkPoint(const QPoint &p, const QWidget *w);

#ifdef Q_OS_MAC
public:
  void restoreFromDock();

private:
  void installDockHandler();
#endif

#ifdef Q_OS_WIN
private:
  Q_SLOT void trayActivated(QSystemTrayIcon::ActivationReason _reason);
#endif
};

}
