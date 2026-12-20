// Copyright (c) 2011-2016 The Cryptonote developers
// Copyright (c) 2011-2013 The Bitcoin Core developers
// Copyright (c) 2015-2016 XDN developers
// Copyright (c) 2016-2026 The Karbo developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <QCloseEvent>
#include <QDialog>
#include <QFileDialog>
#include <QStandardPaths>
#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QProgressDialog>
#include <QSignalBlocker>
#include <QSystemTrayIcon>
#include <QDesktopServices>
#include <QTimer>
#include <QLocale>
#include <QDateTime>
#include <QTranslator>
#include <QToolButton>
#include <QPushButton>
#include <QFontDatabase>
#include <QIcon>
#include <QStatusBar>
#include <QVBoxLayout>
#include <QHBoxLayout>

#include <utility>

#include "MainWindow.h"

#include "Common/Base58.h"
#include "Common/StringTools.h"
#include "Common/Util.h"
#include "CryptoNoteCore/CryptoNoteTools.h"
#include "CryptoNoteConfig.h"
#include "AboutDialog.h"
#include "AnimatedLabel.h"
#include "AddressBookModel.h"
#include "ChangePasswordDialog.h"
#include "ConnectionSettings.h"
#include "WalletRpcSettings.h"
#include "PrivateKeysDialog.h"
#include "ImportKeyDialog.h"
#include "ExportTrackingKeyDialog.h"
#include "ImportTrackingKeyDialog.h"
#include "RestoreFromMnemonicSeedDialog.h"
#include "SignMessageDialog.h"
#include "WebsiteLoginDialog.h"
#include "CurrencyAdapter.h"
#include "ExitWidget.h"
#include "NewPasswordDialog.h"
#include "NodeAdapter.h"
#include "PasswordDialog.h"
#include "Settings.h"
#include "WalletAdapter.h"
#include "WalletEvents.h"
#include "WalletResetConfirmation.h"
#include "SendFrame.h"
#include "InfoDialog.h"
#include "ui_mainwindow.h"
#include "MnemonicSeedDialog.h"
#include "ConfirmSendDialog.h"
#include "TranslatorManager.h"

#ifdef Q_OS_MAC
#include "macdockiconhandler.h"
#endif

namespace WalletGui {

MainWindow* MainWindow::m_instance = nullptr;

MainWindow& MainWindow::instance() {
  if (m_instance == nullptr) {
    m_instance = new MainWindow;
  }

  return *m_instance;
}

MainWindow::MainWindow() : QMainWindow(),
  m_ui(new Ui::MainWindow), m_rebuildProgressDialog(nullptr), m_trayIcon(nullptr), m_tabActionGroup(new QActionGroup(this)), m_isAboutToQuit(false), paymentServer(0),
  maxRecentFiles(10), trayIconMenu(0), toggleHideAction(0), maxProgressBar(100), m_statusBarText("") {
  m_ui->setupUi(this);
  m_connectionStateIconLabel = new QPushButton();
  m_connectionStateIconLabel->setFlat(true); // Make the button look like a label, but clickable
  m_connectionStateIconLabel->setAutoDefault(false);
  m_connectionStateIconLabel->setDefault(false);
  m_connectionStateIconLabel->setFocusPolicy(Qt::NoFocus);
  m_connectionStateIconLabel->setMaximumSize(20, 20);
  m_encryptionStateIconLabel = new QLabel(this);
  m_trackingModeIconLabel = new QLabel(this);
  m_yubiKeyModeIconLabel = new QLabel(this);
  m_remoteModeIconLabel = new QLabel(this);
  m_finalityWarningLabel = new QLabel(this);
  m_syncProgressBar = new QProgressBar();
  m_syncStatusLabel = new QLabel();
  m_synchronizationStateIconLabel = new AnimatedLabel(this);
  connectToSignals();
  createLanguageMenu();
  initUi();
  walletClosed();
}

MainWindow::~MainWindow() {
    delete paymentServer;
    paymentServer = 0;
    //if(m_trayIcon) // Hide tray icon, as deleting will let it linger until quit (on Ubuntu)
    //  m_trayIcon->hide();
    #ifdef Q_OS_MAC
      MacDockIconHandler::cleanup();
    #endif
}

void MainWindow::connectToSignals() {
  connect(&WalletAdapter::instance(), &WalletAdapter::openWalletWithPasswordSignal, this, &MainWindow::askForWalletPassword, Qt::QueuedConnection);
  connect(&WalletAdapter::instance(), &WalletAdapter::changeWalletPasswordSignal, this, &MainWindow::encryptWallet, Qt::QueuedConnection);
  connect(&WalletAdapter::instance(), &WalletAdapter::walletSynchronizationProgressUpdatedSignal,
    this, &MainWindow::walletSynchronizationInProgress, Qt::QueuedConnection);
  connect(&WalletAdapter::instance(), &WalletAdapter::walletSynchronizationCompletedSignal, this, &MainWindow::walletSynchronized
    , Qt::QueuedConnection);
  connect(&WalletAdapter::instance(), &WalletAdapter::walletStateChangedSignal, this, &MainWindow::setStatusBarText);
  connect(&WalletAdapter::instance(), &WalletAdapter::walletInitCompletedSignal, this, &MainWindow::walletOpened);
  connect(&WalletAdapter::instance(), &WalletAdapter::walletCloseCompletedSignal, this, &MainWindow::walletClosed);
  connect(&WalletAdapter::instance(), &WalletAdapter::walletRebuildCompletedSignal,
          this, &MainWindow::walletRebuildCompleted, Qt::QueuedConnection);
  connect(&WalletAdapter::instance(),
          &WalletAdapter::walletConsolidationSuggestedSignal,
          this, &MainWindow::showPqConsolidationSuggestion,
          Qt::QueuedConnection);
  connect(&WalletAdapter::instance(),
          &WalletAdapter::walletConsolidationCompletedSignal,
          this, &MainWindow::showPqConsolidationResult,
          Qt::QueuedConnection);
  connect(&WalletAdapter::instance(), &WalletAdapter::walletTransactionCreatedSignal, this, [this]() {
      QApplication::alert(this);
  });
  connect(&WalletAdapter::instance(), &WalletAdapter::walletSendTransactionCompletedSignal, this, [this](CryptoNote::TransactionId _transactionId, int _error, const QString& _errorString) {
    if (_error == 0) {
      m_ui->m_transactionsAction->setChecked(true);
    }
  });
  connect(&NodeAdapter::instance(), &NodeAdapter::peerCountUpdatedSignal, this, &MainWindow::peerCountUpdated, Qt::QueuedConnection);
  connect(&NodeAdapter::instance(), &NodeAdapter::finalityForkStateChangedSignal, this, &MainWindow::finalityForkStateChanged, Qt::QueuedConnection);
  connect(m_ui->m_exitAction, &QAction::triggered, this, [this]() {
    if (checkWalletIdle()) {
      QApplication::quit();
    }
  });
  connect(m_ui->m_yubiKeyProtectionAction, &QAction::triggered,
          this, &MainWindow::enableYubiKeyProtection);
  connect(m_ui->m_addYubiKeyAction, &QAction::triggered,
          this, &MainWindow::addYubiKeyProtectionKey);
  connect(m_ui->m_autoConsolidationAction, &QAction::toggled,
          this, &MainWindow::setAutoConsolidation);
  connect(m_ui->m_sendFrame, &SendFrame::uriOpenSignal, this, &MainWindow::onUriOpenSignal, Qt::QueuedConnection);
  connect(m_ui->m_noWalletFrame, &NoWalletFrame::createWalletClickedSignal, this, &MainWindow::createWallet, Qt::QueuedConnection);
  connect(m_ui->m_noWalletFrame, &NoWalletFrame::openWalletClickedSignal, this, &MainWindow::openWallet, Qt::QueuedConnection);
  connect(m_ui->m_addressBookFrame, &AddressBookFrame::payToSignal, this, &MainWindow::payTo);
  connect(m_connectionStateIconLabel, SIGNAL(clicked()), this, SLOT(showStatusInfo()));
}

void MainWindow::setMainWindowTitle() {
  setWindowTitle(QString(tr("Discrete Wallet %1")).arg(Settings::instance().getVersion()));
}

void MainWindow::initUi() {
  setMainWindowTitle();
#ifdef Q_OS_WIN32
  createTrayIcon();
#endif

  m_ui->m_aboutCryptonoteAction->setText(QString(tr("About %1 Wallet")).arg(CurrencyAdapter::instance().getCurrencyDisplayName()));

  m_tabActionGroup->addAction(m_ui->m_transactionsAction);
  m_tabActionGroup->addAction(m_ui->m_sendAction);
  m_tabActionGroup->addAction(m_ui->m_receiveAction);
  m_tabActionGroup->addAction(m_ui->m_addressBookAction);
  m_tabActionGroup->addAction(m_ui->m_miningAction);

  // Assemble the left sidebar (account card + vertical nav)
  // and the content area, replacing the former top toolbars.
  buildSidebar();

  m_ui->m_sendFrame->hide();
  m_ui->m_accountFrame->setVisible(false);
  m_ui->m_receiveFrame->hide();
  m_ui->m_transactionsFrame->hide();
  m_ui->m_addressBookFrame->hide();
  m_ui->m_miningFrame->hide();

  m_syncProgressBar->setMaximum(maxProgressBar);
  m_syncProgressBar->setMinimum(0);
  m_syncProgressBar->setValue(0);
  m_syncProgressBar->setTextVisible(false);
  m_syncProgressBar->setMaximumHeight(30);
  m_syncProgressBar->setFixedWidth(180);
  m_syncProgressBar->hide();

  m_syncStatusLabel->hide();

  m_synchronizationStateIconLabel->setFixedSize(20, 20);
  m_synchronizationStateIconLabel->setScaledContents( true );
  m_connectionStateIconLabel->setFixedSize(20, 20);
  m_encryptionStateIconLabel->setFixedSize(20, 20);
  m_encryptionStateIconLabel->setScaledContents( true );
  m_trackingModeIconLabel->setFixedSize(20, 20);
  m_trackingModeIconLabel->setScaledContents( true );
  m_yubiKeyModeIconLabel->setFixedSize(20, 20);
  m_yubiKeyModeIconLabel->setScaledContents(true);
  m_remoteModeIconLabel->setFixedSize(20, 20);
  m_remoteModeIconLabel->setScaledContents( true );

  m_ui->m_transactionsAction->toggle();
  encryptedFlagChanged(false);

  // Render SVG status icons via QIcon at the target size (sharp) instead of
  // QPixmap(svg).scaled() (which rasterizes the SVG at its tiny default size
  // then upscales, producing blur).
  qobject_cast<AnimatedLabel*>(m_synchronizationStateIconLabel)->setSprite(QPixmap(":icons/sync_sprite"), QSize(16, 16), 5, 24);
  m_connectionStateIconLabel->setIcon(QIcon(":icons/disconnected"));
  m_connectionStateIconLabel->setIconSize(QSize(18, 18));
  m_trackingModeIconLabel->setPixmap(QIcon(":icons/tracking").pixmap(96, 96));
  m_yubiKeyModeIconLabel->setPixmap(QIcon(":icons/yubikey").pixmap(96, 96));
  m_remoteModeIconLabel->hide();
  m_trackingModeIconLabel->hide();
  m_yubiKeyModeIconLabel->hide();
  m_trackingModeIconLabel->setToolTip(tr("Tracking wallet. Spending unavailable"));
  m_yubiKeyModeIconLabel->setToolTip(tr("YubiKey protected spending"));
  m_remoteModeIconLabel->setToolTip(tr("Wallet is connected through a remote node."));

  // First-seen finality: amber (not red) status-bar hint, shown only while the
  // node reports it ignored a deeper competing chain. Kept low-key on purpose.
  m_finalityWarningLabel->setText(QChar(0x26A0) + tr(" side chain "));  // U+26A0 warning sign
  m_finalityWarningLabel->setStyleSheet("color: #d18b00;");
  m_finalityWarningLabel->hide();

  m_syncStatusLabel->setMinimumWidth(0);
  m_syncStatusLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
  statusBar()->setSizeGripEnabled(false);
  // Keep the rightmost status indicator clear of the window frame. Additional
  // permanent indicators grow inward from this protected edge.
  statusBar()->setContentsMargins(0, 0, 8, 0);
  statusBar()->addWidget(m_syncStatusLabel, 1);
  statusBar()->addPermanentWidget(m_syncProgressBar);
  statusBar()->addPermanentWidget(m_synchronizationStateIconLabel);
  statusBar()->addPermanentWidget(m_connectionStateIconLabel);
  statusBar()->addPermanentWidget(m_encryptionStateIconLabel);
  statusBar()->addPermanentWidget(m_yubiKeyModeIconLabel);
  statusBar()->addPermanentWidget(m_trackingModeIconLabel);
  statusBar()->addPermanentWidget(m_remoteModeIconLabel);
  statusBar()->addPermanentWidget(m_finalityWarningLabel);
  statusBar()->show();

  QString connection = Settings::instance().getConnection();
  if(connection.compare("remote") == 0) {
    m_remoteModeIconLabel->show();
    m_remoteModeIconLabel->setPixmap(QIcon(":icons/remote_mode").pixmap(96, 96));
  }

  m_ui->m_showMnemonicSeedAction->setEnabled(false);

  m_ui->m_miningOnLaunchAction->setChecked(Settings::instance().isMiningOnLaunchEnabled());
  m_ui->m_startOnLoginAction->setChecked(Settings::instance().isStartOnLoginEnabled());
  m_ui->m_hideEverythingOnLocked->setChecked(Settings::instance().hideEverythingOnLocked());
  m_ui->m_lockWalletAction->setEnabled(false);

  m_ui->menuRecent_wallets->setVisible(false);
  QAction* recentWalletAction = 0;
  for(int i = 0; i < maxRecentFiles; ++i){
    recentWalletAction = new QAction(this);
    recentWalletAction->setVisible(false);
    QObject::connect(recentWalletAction, SIGNAL(triggered()), this, SLOT(openRecent()));
    recentFileActionList.append(recentWalletAction);
  }
  for(int i = 0; i < maxRecentFiles; ++i)
     m_ui->menuRecent_wallets->addAction(recentFileActionList.at(i));
  updateRecentActionList();

#ifdef Q_OS_MAC
  installDockHandler();
#endif

#ifdef Q_OS_WIN
  m_ui->m_minimizeToTrayAction->setVisible(true);
  m_ui->m_closeToTrayAction->setVisible(true);
  m_ui->m_minimizeToTrayAction->setChecked(Settings::instance().isMinimizeToTrayEnabled());
  m_ui->m_closeToTrayAction->setChecked(Settings::instance().isCloseToTrayEnabled());
  toggleHideAction = new QAction(tr("&Show / Hide"), this);
  toggleHideAction->setStatusTip(tr("Show or hide the main window"));
  connect(toggleHideAction, SIGNAL(triggered()), this, SLOT(toggleHidden()));
#endif

#ifndef Q_OS_WIN
  m_ui->m_minimizeToTrayAction->deleteLater();
  m_ui->m_closeToTrayAction->deleteLater();
#endif

  createTrayIconMenu();
}

void MainWindow::scrollToTransaction(const QModelIndex& _index) {
  m_ui->m_transactionsAction->setChecked(true);
  m_ui->m_transactionsFrame->scrollToTransaction(_index);
}

void MainWindow::quit() {
  if (!m_isAboutToQuit) {
    ExitWidget* exitWidget = new ExitWidget(nullptr);
    exitWidget->show();
    m_isAboutToQuit = true;
    m_ui->m_miningFrame->stopMiningForShutdown();
    if(m_trayIcon) // Hide tray icon, as deleting will let it linger until quit (on Ubuntu)
       m_trayIcon->hide();
    close();
  }
}

#ifdef Q_OS_MAC
void MainWindow::restoreFromDock() {
  if (m_isAboutToQuit) {
    return;
  }

  showNormal();
}
#endif

void MainWindow::closeEvent(QCloseEvent* _event) {
#ifdef Q_OS_WIN
  if (m_isAboutToQuit) {
    QMainWindow::closeEvent(_event);
    return;
  } else if (Settings::instance().isCloseToTrayEnabled()) {
    minimizeToTray(true);
    _event->ignore();
  } else {
    if (checkWalletIdle()) {
      QApplication::quit();
    } else {
      _event->ignore();
    }
    return;
  }
#elif defined(Q_OS_LINUX) || defined(Q_OS_FREEBSD)
  if (!m_isAboutToQuit) {
    if (checkWalletIdle()) {
      QApplication::quit();
    } else {
      _event->ignore();
    }
    return;
  }
#endif
  if (!m_isAboutToQuit && !checkWalletIdle()) {
    _event->ignore();
    return;
  }
  QMainWindow::closeEvent(_event);

}

void MainWindow::changeEvent(QEvent* _event) {
#ifdef Q_OS_WIN
  if (!QSystemTrayIcon::isSystemTrayAvailable()) {
    QMainWindow::changeEvent(_event);
    return;
  }
#endif
  switch (_event->type()) {
  // this event is send if a translator is loaded
  case QEvent::LanguageChange:
  {
    //m_ui->retranslateUi(this);
    setMainWindowTitle();
    break;
  }
  // this event is send, if the system language changes
  case QEvent::LocaleChange:
  {
    QString locale = QLocale::system().name();
    locale.truncate(locale.lastIndexOf('_'));
    loadLanguage(locale);
  }
  case QEvent::WindowStateChange:
  {
#ifdef Q_OS_WIN
    if(Settings::instance().isMinimizeToTrayEnabled()) {
      minimizeToTray(isMinimized());
    }
    break;
#endif
  }
  default:
    break;
  }
  QWidget::changeEvent(_event);
  QMainWindow::changeEvent(_event);
}

void MainWindow::buildSidebar() {
  QWidget* central = m_ui->centralwidget;

  // Content area: every view frame stacked in one column. Exactly one is ever
  // visible at a time (driven by the tab actions / wallet state), so the
  // visible one fills the area and the hidden ones take no space.
  QWidget* content = new QWidget(central);
  content->setObjectName(QStringLiteral("m_content"));
  QVBoxLayout* contentLayout = new QVBoxLayout(content);
  contentLayout->setContentsMargins(0, 0, 0, 0);
  contentLayout->setSpacing(0);
  contentLayout->addWidget(m_ui->m_transactionsFrame);
  contentLayout->addWidget(m_ui->m_sendFrame);
  contentLayout->addWidget(m_ui->m_receiveFrame);
  contentLayout->addWidget(m_ui->m_addressBookFrame);
  contentLayout->addWidget(m_ui->m_miningFrame);
  contentLayout->addWidget(m_ui->m_noWalletFrame);

  // Sidebar column.
  m_sidebar = new QWidget(central);
  m_sidebar->setObjectName(QStringLiteral("m_sidebar"));
  m_sidebar->setFixedWidth(250);
  QVBoxLayout* side = new QVBoxLayout(m_sidebar);
  side->setContentsMargins(12, 12, 12, 12);
  side->setSpacing(10);

  side->addWidget(m_ui->m_accountFrame);

  // Vertical nav — QToolButtons bound to the existing (exclusive) tab actions,
  // so they inherit the check state and toggled->setVisible wiring already
  // connected in the .ui.
  QAction* navActions[] = { m_ui->m_transactionsAction, m_ui->m_sendAction,
                            m_ui->m_receiveAction, m_ui->m_addressBookAction,
                            m_ui->m_miningAction };
  QVBoxLayout* nav = new QVBoxLayout();
  nav->setContentsMargins(0, 4, 0, 0);
  nav->setSpacing(2);
  for (QAction* action : navActions) {
    // QToolButton has no icon-text gap property, so pad the label with leading
    // spaces. iconText is what the button shows; menus/tray use text(), so they
    // are unaffected.
    action->setIconText(QStringLiteral("   ") + action->text());
    QToolButton* button = new QToolButton(m_sidebar);
    button->setProperty("sidebarNavigation", true);
    button->setDefaultAction(action);
    button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    button->setIconSize(QSize(20, 20));
    button->setCursor(Qt::PointingHandCursor);
    nav->addWidget(button);
    m_navButtons.append(button);
  }
  side->addLayout(nav);

  side->addStretch(1);

  // Replace the central widget's old grid with [ sidebar | content ]. The
  // account + view frames were reparented out above, so the grid is now empty.
  delete central->layout();
  QHBoxLayout* root = new QHBoxLayout(central);
  root->setContentsMargins(0, 0, 0, 0);
  root->setSpacing(0);
  root->addWidget(m_sidebar);
  root->addWidget(content, 1);

  m_sidebar->setStyleSheet(
    "#m_sidebar { background-color:#10171B; border-right:1px solid #1c262c; }"
    "#m_sidebar QToolButton[sidebarNavigation=\"true\"] { color:#c3cbd1; border:none; border-radius:8px;"
    "  padding:9px 12px; text-align:left; background:transparent; font-size:14px; }"
    "#m_sidebar QToolButton[sidebarNavigation=\"true\"]:hover { background:#17212a; }"
    "#m_sidebar QToolButton[sidebarNavigation=\"true\"]:checked { color:#5FE29F; background:#17251f; }");
}

bool MainWindow::event(QEvent* _event) {
  switch (static_cast<WalletEventType>(_event->type())) {
    case WalletEventType::ShowMessage:
    {
      showMessage(static_cast<ShowMessageEvent*>(_event)->messageText(), static_cast<ShowMessageEvent*>(_event)->messageType());
      return true;
    }
  }

  return QMainWindow::event(_event);
}

void MainWindow::createWallet() {
  QString filePath = QFileDialog::getSaveFileName(this, tr("New wallet file"),
  #ifdef Q_OS_WIN
      //QApplication::applicationDirPath(),
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),

  #else
      QDir::homePath(),
  #endif
      tr("Wallets (*.wallet)")
      );

    if (!filePath.isEmpty() && !filePath.endsWith(".wallet")) {
      filePath.append(".wallet");
    }

    if (!filePath.isEmpty() && !checkWalletIdle()) {
      return;
    }
    if (QFile::exists(filePath)) {
        QFile::remove(filePath);
    }

    if (!filePath.isEmpty()) {
      if (!closeWallet()) {
        return;
      }

      WalletAdapter::instance().setWalletFile(filePath);
      WalletAdapter::instance().createWallet();
    }
}

void MainWindow::openWallet() {
  QString walletDirectory = "";
  QString lastWalletDir = QFileInfo(Settings::instance().getWalletFile()).absolutePath();
  if (!lastWalletDir.isEmpty()) {
    walletDirectory = lastWalletDir;
  } else {
#ifdef Q_OS_WIN
    walletDirectory = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
#else
    walletDirectory = QDir::homePath();
#endif
  }
  QString filePath = QFileDialog::getOpenFileName(this, tr("Open .wallet/.keys file"),
    walletDirectory,
    tr("Wallet (*.wallet *.keys)"));

  if (!filePath.isEmpty()) {

    if (QFile::exists(filePath) && (!filePath.endsWith(".keys") && !filePath.endsWith(".wallet") && !filePath.endsWith(".trackingwallet"))) {
      QMessageBox::warning(this, tr("Wrong wallet file extension"),
                                 tr("Wrong wallet file extension, wallet file should have \".wallet\", \".keys\" or \".trackingwallet\" extension."), QMessageBox::Ok);
      return;
    }

    if (!closeWallet()) {
      return;
    }

    WalletAdapter::instance().setWalletFile(filePath);
    WalletAdapter::instance().open("");
  }
}

void MainWindow::openRecent(){
  QAction *action = qobject_cast<QAction *>(sender());
  if (action) {
    QString filePath = action->data().toString();
    if (!filePath.isEmpty() && QFile::exists(filePath)) {
       if (!closeWallet()) {
         return;
      }
      WalletAdapter::instance().setWalletFile(filePath);
      WalletAdapter::instance().open("");
    } else {
       QMessageBox::warning(this, tr("Recent wallet file not found"), tr("The recent wallet file is missing. Probably it was removed."), QMessageBox::Ok);
    }
  }
}

void MainWindow::importKey() {
  ImportKeyDialog dlg(this);
  if (dlg.exec() == QDialog::Accepted) {
    QString filePath = dlg.getFilePath();
    if (filePath.isEmpty()) {
      return;
    }

    if (!filePath.endsWith(".wallet")) {
      filePath.append(".wallet");
    }

    CryptoNote::AccountKeys keys = dlg.getAccountKeys();

    if (!closeWallet()) {
      return;
    }
    WalletAdapter::instance().setWalletFile(filePath);

    quint32 syncHeight = dlg.getSyncHeight();
    if (syncHeight != 0) {
      WalletAdapter::instance().createWithKeys(keys, syncHeight);
    } else {
      WalletAdapter::instance().createWithKeys(keys);
    }
  }
}

void MainWindow::importTrackingKey() {
  ImportTrackingKeyDialog dlg(this);
  if (dlg.exec() == QDialog::Accepted) {
    QString keyString = dlg.getKeyString().trimmed();
    QString filePath = dlg.getFilePath();
    if (keyString.isEmpty() || filePath.isEmpty()) {
      return;
    }

    if (!filePath.endsWith(".wallet")) {
      filePath.append(".wallet");
    }

    CryptoNote::AccountKeys keys = dlg.getAccountKeys();
    CryptoNote::PqTrackingKeys trackingKeys = dlg.getTrackingKeys();

    if (!closeWallet()) {
      return;
    }
    Settings::instance().setTrackingMode(true);
    WalletAdapter::instance().setWalletFile(filePath);

    quint32 syncHeight = dlg.getSyncHeight();
    if (syncHeight != 0) {
      WalletAdapter::instance().createTrackingWallet(keys, trackingKeys, syncHeight);
    } else {
      WalletAdapter::instance().createTrackingWallet(keys, trackingKeys);
    }
  }
}

void MainWindow::isTrackingMode() {
  m_ui->m_sendFrame->hide();
  m_ui->m_transactionsAction->trigger();
  m_ui->m_sendAction->setEnabled(false);
  m_ui->m_openUriAction->setEnabled(false);
  m_ui->m_showMnemonicSeedAction->setEnabled(false);
  m_trackingModeIconLabel->show();
}

void MainWindow::restoreFromMnemonicSeed() {
  RestoreFromMnemonicSeedDialog dlg(this);
  if (dlg.exec() == QDialog::Accepted) {
    QString filePath = dlg.getFilePath();
    if (filePath.isEmpty()) {
      return;
    }

    if (!filePath.endsWith(".wallet")) {
      filePath.append(".wallet");
    }

    CryptoNote::AccountKeys keys = dlg.getAccountKeys();

    if (!closeWallet()) {
      return;
    }
    WalletAdapter::instance().setWalletFile(filePath);

    quint32 syncHeight = dlg.getSyncHeight();
    if (syncHeight != 0) {
      WalletAdapter::instance().createWithKeys(keys, syncHeight);
    } else {
      WalletAdapter::instance().createWithKeys(keys);
    }
  }
}

void MainWindow::createLanguageMenu(void)
{
  QActionGroup* langGroup = new QActionGroup(m_ui->menuLanguage);
  langGroup->setExclusive(true);
  connect(langGroup, SIGNAL(triggered(QAction*)), this, SLOT(slotLanguageChanged(QAction*)));

  QString defaultLocale = Settings::instance().getLanguage();
  if (defaultLocale.isEmpty()){
    defaultLocale = QLocale::system().name().section('_', 0, 0);
  }

  // Get the path that we already detected in TranslatorManager
  m_langPath = TranslatorManager::instance()->getLangPath();
  // -----------------------

  QDir dir(m_langPath);

  // Use *.qm to ensure 'ua.qm' is caught even if the filter is picky
  QStringList fileNames = dir.entryList(QStringList("*.qm"), QDir::Files);

  for (int i = 0; i < fileNames.size(); ++i) {
    QString file = fileNames[i];
    QString locale = QFileInfo(file).baseName(); // Gets "ua" from "ua.qm"

    // Convert "ua" or "uk" to a readable name like "Українська"
    QString lang = QLocale(locale).nativeLanguageName();

    // Fallback if QLocale doesn't recognize "ua"
    if (lang.isEmpty()) lang = locale;

    QAction *action = new QAction(lang, this);
    action->setCheckable(true);
    action->setData(locale);
    m_ui->menuLanguage->addAction(action);
    langGroup->addAction(action);

    if (defaultLocale == locale) {
      action->setChecked(true);
    }
  }
}

void MainWindow::slotLanguageChanged(QAction* action)
{
    if (!action)
        return;

    QString lang = action->data().toString();
    TranslatorManager::instance()->switchLanguage(lang);
    loadLanguage(lang);
}

void MainWindow::loadLanguage(const QString& rLanguage)
{
    QLocale locale(rLanguage);
    QString languageName = QLocale::languageToString(locale.language());

    setStatusBarText(tr("Language changed to %1").arg(languageName));
    setStatusBarText(QString(tr("Language changed to %1").arg(languageName)));
    QMessageBox::information(this, tr("Language was changed"),
                             tr("Language changed to %1. The change will take effect after restarting the wallet.").arg(languageName), QMessageBox::Ok);
}

void MainWindow::DisplayCmdLineHelp() {
    CommandLineParser cmdLineParser(nullptr);
//  QMessageBox::information(nullptr, QObject::tr("Help"), cmdLineParser.getHelpText());
    QMessageBox *msg = new QMessageBox(QMessageBox::Information, QObject::tr("Help"),
                       cmdLineParser.getHelpText(),
                       QMessageBox::Ok, this);
    msg->setInformativeText(tr("More info can be found at discrete.cash in Documentation section"));
    QFont font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    msg->setFont(font);
    QSpacerItem* horizontalSpacer = new QSpacerItem(650, 0, QSizePolicy::Minimum, QSizePolicy::Expanding);
        QGridLayout* layout = (QGridLayout*)msg->layout();
        layout->addItem(horizontalSpacer, layout->rowCount(), 0, 1, layout->columnCount());
    msg->exec();
}

void MainWindow::openConnectionSettings() {
  ConnectionSettingsDialog dlg(&MainWindow::instance());
  dlg.initConnectionSettings();
  if (dlg.exec() == QDialog::Accepted) {
    QString connection = dlg.getConnectionMode();
    Settings::instance().setConnection(connection);

    if (connection.compare("remote") == 0) {
      NodeSetting remoteNode = dlg.getRemoteNode();
      Settings::instance().setCurrentRemoteNode(remoteNode);
    }

    quint16 daemonPort = dlg.getLocalDaemonPort();
    Settings::instance().setCurrentLocalDaemonPort(daemonPort);

    quint16 connCount = dlg.getConnectionsCount();
    Settings::instance().setConnectionsCount(connCount);

    QMessageBox::information(this, tr("Connection settings changed"), tr("Connection mode will be changed after restarting the wallet."), QMessageBox::Ok);
  }
}

void MainWindow::openWalletRpcSettings() {
  WalletRpcSettingsDialog dlg(&MainWindow::instance());
  if (dlg.exec() == QDialog::Accepted) {
    QMessageBox::information(this, tr("Wallet RPC settings changed"), tr("Changes will take effect when you restart the wallet."), QMessageBox::Ok);
  }
}

void MainWindow::showStatusInfo() {
  InfoDialog dlg(this);
  dlg.exec();
}

void MainWindow::backupWallet() {
  QString filePath = QFileDialog::getSaveFileName(this, tr("Backup wallet to..."),
  #ifdef Q_OS_WIN
      //QApplication::applicationDirPath(),
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),
  #else
      QDir::homePath(),
  #endif
      tr("Wallets (*.wallet)")
      );
    if (!filePath.isEmpty() && !filePath.endsWith(".wallet")) {
      filePath.append(".wallet");
    }

    if (!filePath.isEmpty() && !QFile::exists(filePath) && checkWalletIdle()) {
      WalletAdapter::instance().backup(filePath);
    }
}

void MainWindow::rescanWallet() {
  Q_ASSERT(WalletAdapter::instance().isOpen());
  QMessageBox confirmation(
      QMessageBox::Question, tr("Rescan wallet"),
      tr("Rebuild blockchain-derived wallet history while preserving stored "
         "recipient addresses and payment proofs?\n\n"
         "Standard rescan uses this wallet's saved legacy-output range. "
         "Use Legacy output recovery only for a missed payment sent by "
         "older wallet software."),
      QMessageBox::NoButton, this);
  QPushButton* rescanButton = confirmation.addButton(
      tr("Standard rescan"), QMessageBox::AcceptRole);
  QPushButton* legacyRecoveryButton = confirmation.addButton(
      tr("Legacy output recovery..."), QMessageBox::ActionRole);
  QPushButton* cancelButton = confirmation.addButton(QMessageBox::Cancel);
  confirmation.setDefaultButton(cancelButton);
  confirmation.setEscapeButton(cancelButton);
  confirmation.exec();
  if (confirmation.clickedButton() == rescanButton &&
      WalletAdapter::instance().canRebuildWallet()) {
    startWalletRebuild(false);
  } else if (confirmation.clickedButton() == legacyRecoveryButton &&
             WalletAdapter::instance().canRebuildWallet()) {
    // The backend window is an exclusive bound with 0 = off, so the highest
    // recoverable T is window - 1. Suggest the range older wallet builds
    // always scanned, [0, 64), when nothing is stored for this wallet yet.
    const quint32 currentWindow =
        Settings::instance().getPqLegacyScanWindow();
    const int suggestedHighestT =
        currentWindow > 1 ? static_cast<int>(currentWindow - 1) : 63;
    bool accepted = false;
    const int highestLegacyT = QInputDialog::getInt(
        this, tr("Legacy output recovery"),
        tr("Highest legacy routing index T to scan (inclusive).\n\n"
           "The range is saved for this wallet, so future synchronization "
           "continues to detect older-format payments without another "
           "recovery rescan. Larger ranges make legacy fallback scanning "
           "slower."),
        suggestedHighestT, 1,
        static_cast<int>(CryptoNote::WalletLegacy::MAX_PQ_LEGACY_SCAN_WINDOW - 1),
        1, &accepted);
    if (accepted) {
      const quint32 requestedWindow =
          static_cast<quint32>(highestLegacyT) + 1;
      Settings::instance().setPqLegacyScanWindow(requestedWindow);
      startWalletRebuild(false, requestedWindow);
    }
  }
}

void MainWindow::resetWallet() {
  Q_ASSERT(WalletAdapter::instance().isOpen());
  const auto stillCurrent = []() {
    return WalletAdapter::instance().canRebuildWallet();
  };
  if (confirmDestructiveWalletReset(this, stillCurrent)) {
    startWalletRebuild(true);
  }
}

void MainWindow::startWalletRebuild(bool _destructive,
                                    quint32 _pqLegacyScanWindow) {
  m_ui->m_rescanAction->setEnabled(false);
  m_ui->m_resetAction->setEnabled(false);
  m_rebuildProgressDialog = new QProgressDialog(
      _destructive
          ? tr("Removing stored recipient metadata and rebuilding wallet history...")
          : tr("Rebuilding wallet history while preserving recipient metadata..."),
      QString(), 0, 0, this);
  m_rebuildProgressDialog->setWindowTitle(
      _destructive ? tr("Resetting wallet") : tr("Rescanning wallet"));
  m_rebuildProgressDialog->setCancelButton(nullptr);
  m_rebuildProgressDialog->setWindowModality(Qt::ApplicationModal);
  m_rebuildProgressDialog->setMinimumDuration(0);
  m_rebuildProgressDialog->setAutoClose(false);
  m_rebuildProgressDialog->setAutoReset(false);
  m_rebuildProgressDialog->setWindowFlag(Qt::WindowCloseButtonHint, false);
  m_rebuildProgressDialog->show();

  if (_destructive) {
    QTimer::singleShot(0, &WalletAdapter::instance(),
                       &WalletAdapter::reset);
  } else if (_pqLegacyScanWindow != 0) {
    QTimer::singleShot(
        0, &WalletAdapter::instance(),
        [_pqLegacyScanWindow]() {
          WalletAdapter::instance().rescanWithPqLegacyScanWindow(
              _pqLegacyScanWindow);
        });
  } else {
    QTimer::singleShot(0, &WalletAdapter::instance(),
                       &WalletAdapter::rescan);
  }
}

void MainWindow::walletRebuildCompleted(int _error, const QString& _errorText) {
  if (m_rebuildProgressDialog != nullptr) {
    m_rebuildProgressDialog->close();
    m_rebuildProgressDialog->deleteLater();
    m_rebuildProgressDialog = nullptr;
  }

  const bool rebuildAvailable = WalletAdapter::instance().canRebuildWallet();
  m_ui->m_rescanAction->setEnabled(rebuildAvailable);
  m_ui->m_resetAction->setEnabled(rebuildAvailable);

  if (_error != 0) {
    QMessageBox::critical(
        this, tr("Wallet rebuild failed"),
        _errorText.isEmpty()
            ? tr("The wallet could not be rebuilt. Error code: %1").arg(_error)
            : _errorText);
  }
}

void MainWindow::openLogFile() {
  QString pathLog = Settings::instance().getDataDir().absoluteFilePath(QApplication::applicationName() + ".log");
  if (!pathLog.isEmpty()) {
    QDesktopServices::openUrl(QUrl::fromLocalFile(pathLog));
  }
}

void MainWindow::showPrivateKeys() {
  if (!confirmWithPassword()) {
    return;
  }

  PrivateKeysDialog dlg(this);
  dlg.walletOpened();
  dlg.exec();
}

void MainWindow::showMnemonicSeed() {
  if (!confirmWithPassword()) {
    return;
  }

  if (WalletAdapter::instance().isYubiKeyProtected()) {
    QTimer::singleShot(0, this, [this]() {
      if (!WalletAdapter::instance().isOpen()) {
        return;
      }

      QString mnemonicSeed = WalletAdapter::instance().getMnemonicSeed(QString(), winId());
      if (mnemonicSeed.isEmpty()) {
        return;
      }

      // Return to Qt's normal event loop before creating another native window.
      // Windows Security and the temporary WebAuthn owner can then finish their
      // teardown, instead of the mnemonic dialog exposing an unpainted surface.
      QTimer::singleShot(0, this,
          [this, mnemonicSeed = std::move(mnemonicSeed)]() mutable {
        if (!WalletAdapter::instance().isOpen() ||
            !WalletAdapter::instance().isYubiKeyProtected()) {
          mnemonicSeed.fill(QChar(u'\0'));
          return;
        }

        auto* dlg = new MnemonicSeedDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->setProtectedMnemonicSeed(mnemonicSeed);
        mnemonicSeed.fill(QChar(u'\0'));
        mnemonicSeed.clear();

        // open() is window-modal but does not start a nested event loop. The
        // regular GUI loop remains free to perform the dialog's first paint.
        dlg->open();
      });
    });
    return;
  }

  MnemonicSeedDialog dlg(this);
  dlg.walletOpened();
  dlg.exec();
}

void MainWindow::exportTrackingKey() {
  if (!confirmWithPassword()) {
    return;
  }

  ExportTrackingKeyDialog dlg(this);
  dlg.walletOpened();
  dlg.exec();
}

void MainWindow::signMessage() {
  if (!confirmWithPassword()) {
    return;
  }

  SignMessageDialog dlg(this);
  dlg.walletOpened();
  dlg.sign();
  dlg.exec();
}

void MainWindow::verifyMessage() {
  SignMessageDialog dlg(this);
  dlg.walletOpened();
  dlg.verify();
  dlg.exec();
}

void MainWindow::handlePaymentRequest(QString _request) {
  const bool websiteLogin = WebsiteLoginDialog::isLoginRequest(_request);
  if (websiteLogin && !WebsiteLoginDialog::isValidLoginRequest(_request)) {
    showMessage(tr("Start sign-in on the Discrete Services website. The link must contain only its browser intent binding, without a challenge or callback."), QtWarningMsg);
    return;
  }
  if (websiteLogin && QApplication::activeModalWidget() && QApplication::activeModalWidget()->objectName() == "website-login") {
    QApplication::activeModalWidget()->raise();
    return;
  }
  if (WalletAdapter::instance().isOpen() && Settings::instance().isTrackingMode()) {
    m_pendingPaymentRequest.clear();
    isTrackingMode();
    showNormal();
    raise();
    activateWindow();
    showMessage(websiteLogin ? tr("A tracking wallet cannot approve website sign-in.") : tr("A tracking wallet cannot send payments."), QtWarningMsg);
    return;
  }

  if (!WalletAdapter::instance().isOpen() || !m_ui->m_sendAction->isEnabled()) {
    // A protocol handler can deliver the URI before the last wallet has
    // finished opening. Keep the latest request and apply it once Send is
    // actually available instead of parsing it into a hidden, disabled frame.
    m_pendingPaymentRequest = _request;
    showNormal();
    raise();
    activateWindow();
    return;
  }

  if (QWidget* modalWidget = QApplication::activeModalWidget()) {
    m_pendingPaymentRequest = _request;
    if (QDialog* modalDialog = qobject_cast<QDialog*>(modalWidget)) {
      connect(modalDialog, &QDialog::finished, this, [this](int) {
        if (m_pendingPaymentRequest.isEmpty()) {
          return;
        }

        const QString pendingPaymentRequest = m_pendingPaymentRequest;
        m_pendingPaymentRequest.clear();
        QTimer::singleShot(0, this, [this, pendingPaymentRequest]() {
          handlePaymentRequest(pendingPaymentRequest);
        });
      }, Qt::SingleShotConnection);
    }
    return;
  }

  m_pendingPaymentRequest.clear();
  if (websiteLogin) {
    showNormal(); raise(); activateWindow();
    WebsiteLoginDialog dialog(
        [] { return WalletAdapter::instance().isOpen() ? WalletAdapter::instance().getAddress() : QString(); },
        [](const QString& message) { return WalletAdapter::instance().signMessage(message); }, WebsiteLoginDialog::loginIntent(_request), this);
    dialog.exec();
    return;
  }
  m_ui->m_sendAction->trigger();
  m_ui->m_sendFrame->parsePaymentRequest(_request);
  showNormal();
  raise();
  activateWindow();
}

void MainWindow::onUriOpenSignal() {
  if (Settings::instance().isTrackingMode()) {
      isTrackingMode();
      return;
  }
  m_ui->m_sendAction->trigger();
}

void MainWindow::encryptWallet() {
  if (!checkWalletIdle()) {
    return;
  }
  if (Settings::instance().isEncrypted()) {
    bool error = false;
    do {
      ChangePasswordDialog dlg(this);
      if (dlg.exec() == QDialog::Rejected || !checkWalletIdle()) {
        return;
      }

      QString oldPassword = dlg.getOldPassword();
      QString newPassword = dlg.getNewPassword();
      error = !WalletAdapter::instance().changePassword(oldPassword, newPassword);
    } while (error);
  } else {
    NewPasswordDialog dlg(this);
    if (dlg.exec() == QDialog::Accepted && checkWalletIdle()) {
      QString password = dlg.getPassword();
      if (password.isEmpty()) {
        return;
      }

      encryptedFlagChanged(WalletAdapter::instance().changePassword("", password));
    }
  }
}

void MainWindow::handleYubiKeyBypassFiles() {
#ifndef Q_OS_WIN
  return;
#else
  const QStringList bypassFiles =
      WalletAdapter::instance().yubiKeyBypassFiles();
  if (bypassFiles.isEmpty()) {
    return;
  }

  QMessageBox warning(
      QMessageBox::Critical,
      tr("Full-wallet files bypass YubiKey protection"),
      tr("This protected wallet has known local files that may still contain its unprotected spend seed:\n\n%1\n\n"
         "Anyone who obtains one of those full-wallet files can bypass every YubiKey. Confirm that you have the mnemonic, then delete these files directly. They will not be sent to the Recycle Bin.\n\n"
         "The wallet cannot remove copies elsewhere, cloud history, filesystem snapshots, or recoverable SSD blocks.")
          .arg(bypassFiles.join(QStringLiteral("\n"))),
      QMessageBox::NoButton,
      this);
  QPushButton* deleteButton = warning.addButton(
      tr("I have the mnemonic - delete files"), QMessageBox::DestructiveRole);
  warning.addButton(tr("Keep files (protection can be bypassed)"),
                    QMessageBox::RejectRole);
  warning.setDefaultButton(deleteButton);
  warning.exec();
  if (warning.clickedButton() != deleteButton) {
    m_yubiKeyModeIconLabel->setToolTip(
        tr("WARNING: known full-wallet files can bypass YubiKey protected spending."));
    QMessageBox::critical(
        this,
        tr("YubiKey protection remains bypassable"),
        tr("The files were kept. This wallet must not be treated as YubiKey protected until every full-wallet copy is removed or secured offline."));
    return;
  }

  QStringList removedFiles;
  QString error;
  if (!WalletAdapter::instance().removeYubiKeyBypassFiles(
          removedFiles, error)) {
    m_yubiKeyModeIconLabel->setToolTip(
        tr("WARNING: known full-wallet files can bypass YubiKey protected spending."));
    QMessageBox::critical(this, tr("Could not remove bypass files"), error);
    return;
  }

  QMessageBox::information(
      this,
      tr("Full-wallet bypass files removed"),
      tr("These files were deleted directly, not moved to the Recycle Bin:\n\n%1\n\n"
         "A new automatic backup made from the open protected tracking wallet will contain the same YubiKey protection.")
          .arg(removedFiles.join(QStringLiteral("\n"))));
#endif
}

void MainWindow::enableYubiKeyProtection() {
#ifndef Q_OS_WIN
  QMessageBox::critical(this, tr("YubiKey protected spending"),
      tr("This feature is currently available only on Windows."));
  return;
#else
  if (m_ui->m_miningFrame->isSoloRunning()) {
    QMessageBox::critical(this, tr("YubiKey protected spending"),
        tr("Stop mining before enabling protection. The miner holds a signing key in memory for its entire session."));
    return;
  }

  bool mnemonicConfirmed = false;
  {
    QMessageBox recoveryWarning(
        QMessageBox::Warning,
        tr("Confirm mnemonic recovery before continuing"),
        tr("Before registering any YubiKey, make sure you have correctly written down the wallet's mnemonic and can read it back. The mnemonic is the final recovery method if every enrolled YubiKey is lost, damaged, or becomes unusable.\n\n"
           "No full pre-YubiKey wallet will be kept. After a protected tracking wallet and its protected backup have been written and verified, known full-wallet bypass copies beside this wallet (old .backup, .temp, and pre-yubikey files) will be deleted directly, not sent to the Recycle Bin. Copies elsewhere, cloud version history, filesystem snapshots, and forensic SSD recovery cannot be removed or ruled out by the wallet.\n\n"
           "Do not continue unless the mnemonic is available."),
        QMessageBox::NoButton,
        this);
    QPushButton* continueButton = recoveryWarning.addButton(
        tr("I have the mnemonic - continue"), QMessageBox::AcceptRole);
    QPushButton* cancelButton = recoveryWarning.addButton(QMessageBox::Cancel);
    // Qlementine renders the default button with the wallet's green primary
    // treatment. Making Cancel the default left the actual continuation action
    // looking like unframed text on the dark dialog.
    recoveryWarning.setDefaultButton(continueButton);
    recoveryWarning.setEscapeButton(cancelButton);
    recoveryWarning.exec();
    mnemonicConfirmed = recoveryWarning.clickedButton() == continueButton;
  }
  if (!mnemonicConfirmed) {
    return;
  }

  QString verifiedPassword;
  if (!confirmWithPassword(&verifiedPassword)) {
    return;
  }

  bool accepted = false;
  const QString label = QInputDialog::getText(
      this,
      tr("Name the first YubiKey"),
      tr("Name for the first physical YubiKey:"),
      QLineEdit::Normal,
      tr("Primary YubiKey"),
      &accepted).trimmed();
  if (!accepted) {
    verifiedPassword.fill(QChar());
    return;
  }
  if (label.isEmpty() || label.size() > 64) {
    verifiedPassword.fill(QChar());
    QMessageBox::critical(this, tr("Name the first YubiKey"),
        tr("The label must contain between 1 and 64 characters."));
    return;
  }

  QString protectedBackupPath;
  QStringList removedBypassFiles;
  QString warning;
  QString error;
  const bool enabled = WalletAdapter::instance().enableYubiKeyProtection(
      winId(), label, verifiedPassword, protectedBackupPath,
      removedBypassFiles, warning, error);
  verifiedPassword.fill(QChar());
  if (!enabled) {
    QMessageBox::critical(this, tr("YubiKey protected spending"), error);
    return;
  }

  Settings::instance().setTrackingMode(false);
  Settings::instance().setAutoConsolidationEnabled(false);
  {
    const QSignalBlocker blocker(m_ui->m_autoConsolidationAction);
    m_ui->m_autoConsolidationAction->setChecked(false);
    m_ui->m_autoConsolidationAction->setEnabled(false);
  }
  m_ui->m_yubiKeyProtectionAction->setEnabled(false);
  m_ui->m_yubiKeyProtectionAction->setText(tr("YubiKey protected spending enabled"));
  m_ui->m_addYubiKeyAction->setEnabled(true);
  m_ui->m_miningAction->setEnabled(false);
  m_yubiKeyModeIconLabel->show();
  m_yubiKeyModeIconLabel->setToolTip(
      tr("YubiKey protected spending. Enrolled key: %1; add a backup YubiKey.")
          .arg(label));
  m_ui->m_showMnemonicSeedAction->setEnabled(true);
  QMessageBox::information(
      this,
      tr("YubiKey protected spending enabled"),
      tr("The active wallet and its automatic backup were saved as self-contained tracking-only protected wallets and reopened for validation. No full pre-YubiKey wallet was created.\n\n"
         "Protected automatic backup:\n%1\n\n"
         "Known local full-wallet bypass files removed directly (not Recycle Bin):\n%2")
          .arg(protectedBackupPath,
               removedBypassFiles.isEmpty()
                   ? tr("None found")
                   : removedBypassFiles.join(QStringLiteral("\n"))) +
      tr("\n\nThe first physical key is stored as \"%1\". Use Wallet > Add backup YubiKey... and test a second key before treating protected mode as recoverable.")
          .arg(label));
  if (!warning.isEmpty()) {
    QMessageBox::warning(this, tr("Protected backup warning"), warning);
  }
#endif
}

void MainWindow::addYubiKeyProtectionKey() {
#ifndef Q_OS_WIN
  QMessageBox::critical(this, tr("Add backup YubiKey"),
      tr("This feature is currently available only on Windows."));
  return;
#else
  if (!WalletAdapter::instance().isYubiKeyProtected()) {
    QMessageBox::critical(this, tr("Add backup YubiKey"),
        tr("Open a YubiKey-protected wallet first."));
    return;
  }
  if (!confirmWithPassword()) {
    return;
  }

  const int nextNumber = WalletAdapter::instance().yubiKeyCount() + 1;
  bool accepted = false;
  QString label = QInputDialog::getText(
      this,
      tr("Add backup YubiKey"),
      tr("Label for the new physical key:"),
      QLineEdit::Normal,
      tr("Backup YubiKey %1").arg(nextNumber),
      &accepted).trimmed();
  if (!accepted) {
    return;
  }
  if (label.isEmpty() || label.size() > 64) {
    QMessageBox::critical(this, tr("Add backup YubiKey"),
        tr("The label must contain between 1 and 64 characters."));
    return;
  }

  // Let the password and label dialogs fully close before the first WebAuthn
  // request, preserving the tested Windows Security window ordering.
  QTimer::singleShot(0, this, [this, label]() {
    QString error;
    if (!WalletAdapter::instance().addYubiKeyProtectionKey(winId(), label, error)) {
      if (!error.isEmpty()) {
        QMessageBox::critical(this, tr("Failed to add backup YubiKey"), error);
      }
      return;
    }

    const int keyCount = WalletAdapter::instance().yubiKeyCount();
    m_yubiKeyModeIconLabel->setToolTip(
        tr("YubiKey protected spending. %1 independently usable keys enrolled.")
            .arg(keyCount));
    QMessageBox::information(
        this,
        tr("Backup YubiKey added"),
        tr("The new key was enrolled and verified. This wallet now has %1 independently usable YubiKeys.\n\n"
           "Do not trust the backup blindly: close the wallet, remove the primary key, reopen it, and test a protected operation using only the backup key.\n\n"
           "The new encrypted key entry is stored inside the .wallet file. Older prototype builds intentionally cannot open this protected-wallet format.")
            .arg(keyCount));
  });
#endif
}

bool MainWindow::checkWalletIdle() {
  if (WalletAdapter::instance().isWalletOperationInProgress()) {
    setStatusBarText(tr("Wait for the current wallet operation to finish."));
    return false;
  }
  return true;
}

bool MainWindow::closeWallet() {
  if (!checkWalletIdle()) {
    return false;
  }
  if (WalletAdapter::instance().isOpen()) {
    m_ui->m_miningFrame->stopMiningForShutdown();
    WalletAdapter::instance().close();
  }
  return true;
}

void MainWindow::updateRecentActionList(){
  QStringList recentFilePaths = Settings::instance().getRecentWalletsList();
  if(recentFilePaths.isEmpty())
    m_ui->menuRecent_wallets->setVisible(false);

  if(recentFilePaths.size() != 0) {
    int itEnd = 0;
    if(recentFilePaths.size() <= maxRecentFiles)
        itEnd = recentFilePaths.size();
    else
        itEnd = maxRecentFiles;

    for (int i = 0; i < itEnd; ++i) {
        QString strippedName = QFileInfo(recentFilePaths.at(i)).absoluteFilePath();
        recentFileActionList.at(i)->setText(strippedName);
        recentFileActionList.at(i)->setData(recentFilePaths.at(i));
        recentFileActionList.at(i)->setVisible(true);
    }
    for (int i = itEnd; i < maxRecentFiles; ++i)
        recentFileActionList.at(i)->setVisible(false);
  } else {
      m_ui->menuRecent_wallets->setVisible(false);
  }
}

void MainWindow::aboutQt() {
  QMessageBox::aboutQt(this);
}

void MainWindow::setStartOnLogin(bool _on) {
  Settings::instance().setStartOnLoginEnabled(_on);
  m_ui->m_startOnLoginAction->setChecked(Settings::instance().isStartOnLoginEnabled());
}

void MainWindow::setMiningOnLaunch(bool _on) {
  Settings::instance().setMiningOnLaunchEnabled(_on);
  m_ui->m_miningOnLaunchAction->setChecked(Settings::instance().isMiningOnLaunchEnabled());
}

void MainWindow::setMinimizeToTray(bool _on) {
#ifdef Q_OS_WIN
  Settings::instance().setMinimizeToTrayEnabled(_on);
  m_ui->m_minimizeToTrayAction->setChecked(Settings::instance().isMinimizeToTrayEnabled());
#endif
}

void MainWindow::setCloseToTray(bool _on) {
#ifdef Q_OS_WIN
  Settings::instance().setCloseToTrayEnabled(_on);
  m_ui->m_closeToTrayAction->setChecked(Settings::instance().isCloseToTrayEnabled());
#endif
}

void MainWindow::hideEverythingOnLocked(bool _on) {
  Settings::instance().setHideEverythingOnLocked(_on);
  m_ui->m_hideEverythingOnLocked->setChecked(Settings::instance().hideEverythingOnLocked());
}

void MainWindow::about() {
  AboutDialog dlg(this);
  dlg.exec();
}

void MainWindow::setStatusBarText(const QString& _text) {
  m_statusBarText = _text;
  m_syncStatusLabel->setText(m_statusBarText);
  m_syncStatusLabel->setVisible(!m_statusBarText.isEmpty());
}

void MainWindow::finalityForkStateChanged(bool _active) {
  // Deliberately low-key: this is usually just a brief connectivity hiccup that
  // left the node on a side chain. No funds are at risk; the out-of-band explorer
  // check is what tells the user whether their node is genuinely behind.
  const QString message = tr(
    "Your node ignored a deeper competing chain - most likely just a brief connectivity "
    "hiccup that left it on a side chain. Nothing to worry about and your funds are safe.\n\n"
    "If your balance looks off, your node may be a little behind: check the current chain on "
    "the official block explorer. A node that stays behind can be returned to the main chain "
    "with the resync recovery step (see the recovery guide).");

  m_finalityWarningLabel->setToolTip(message);
  m_finalityWarningLabel->setVisible(_active);

  if (_active && m_trayIcon != nullptr && QSystemTrayIcon::supportsMessages()) {
    // A gentle, non-modal toast rather than a modal popup — keep it casual.
    m_trayIcon->showMessage(tr("Discrete"), message, QSystemTrayIcon::Information, 12000);
  }
}

void MainWindow::showMessage(const QString& _text, QtMsgType _type) {
  switch (_type) {
  case QtCriticalMsg:
    QMessageBox::critical(this, tr("Wallet error"), _text);
    break;
  case QtDebugMsg:
    QMessageBox::information(this, tr("Wallet"), _text);
    break;
  case QtWarningMsg:
    QMessageBox::warning(this, tr("Wallet warning"), _text);
    break;
  default:
    break;
  }
}

void MainWindow::askForWalletPassword(bool _error) {
  PasswordDialog dlg(_error, this);
  if (dlg.exec() == QDialog::Accepted) {
    QString password = dlg.getPassword();
    WalletAdapter::instance().open(password);
  }
}

void MainWindow::lockWalletWithPassword() {
  if (!checkWalletIdle()) {
    return;
  }
  bool hide = Settings::instance().hideEverythingOnLocked();

  if (hide) {
    m_ui->m_accountFrame->setVisible(false);
    m_ui->m_receiveFrame->hide();
    m_ui->m_sendFrame->hide();
    m_ui->m_transactionsFrame->hide();
    m_ui->m_addressBookFrame->hide();
  }
  bool keep_asking = true;
  bool wrong_pass = false;
  do {
    PasswordDialog dlg(wrong_pass, this);
    if (dlg.exec() == QDialog::Accepted) {
      if (!checkWalletIdle()) {
        break;
      }
      QString password = dlg.getPassword();
      keep_asking = !WalletAdapter::instance().tryOpen(password);
      wrong_pass = keep_asking;
    }
    else {
      if (closeWallet()) {
        return;
      }
      break;
    }
  } while (keep_asking);

  if (hide) {
    m_ui->m_accountFrame->setVisible(true);
    m_ui->m_transactionsAction->trigger();
  }
}

bool MainWindow::confirmWithPassword(QString* _verifiedPassword) {
  if (_verifiedPassword != nullptr) {
    _verifiedPassword->clear();
  }
  if (!checkWalletIdle()) {
    return false;
  }
  if (!Settings::instance().isEncrypted() && WalletAdapter::instance().tryOpen(""))
    return true;

  PasswordDialog dlg(false, this);
  if (dlg.exec() == QDialog::Accepted) {
    if (!checkWalletIdle()) {
      return false;
    }
    QString password = dlg.getPassword();
    if (!WalletAdapter::instance().tryOpen(password)) {
      QMessageBox::critical(nullptr, tr("Incorrect password"), tr("Wrong password."), QMessageBox::Ok);
      return false;
    } else {
      if (_verifiedPassword != nullptr) {
        *_verifiedPassword = password;
      }
      return true;
    }
  }

  return false;
}

void MainWindow::encryptedFlagChanged(bool _encrypted) {
  m_ui->m_encryptWalletAction->setEnabled(!_encrypted);
  m_ui->m_changePasswordAction->setEnabled(_encrypted);
  QString encryptionIconPath = _encrypted ? ":icons/encrypted" : ":icons/decrypted";
  m_encryptionStateIconLabel->setPixmap(QIcon(encryptionIconPath).pixmap(96, 96));
  QString encryptionLabelTooltip = _encrypted ? tr("Encrypted") : tr("Not encrypted");
  m_encryptionStateIconLabel->setToolTip(encryptionLabelTooltip);
  m_ui->m_lockWalletAction->setEnabled(_encrypted);
}

void MainWindow::peerCountUpdated(quint64 _peerCount) {
  QString connectionIconPath = _peerCount > 0 ? ":icons/connected" : ":icons/disconnected";
  m_connectionStateIconLabel->setIcon(QIcon(connectionIconPath));
  m_connectionStateIconLabel->setToolTip(QString(tr("%n active connection(s)", "", _peerCount)));
}

void MainWindow::walletSynchronizationInProgress(uint32_t _current, uint32_t _total) {
  const uint32_t progressActOffset = 500;
  bool progressAct = false;
  uint32_t syncProgress = 0;
  qobject_cast<AnimatedLabel*>(m_synchronizationStateIconLabel)->startAnimation();
  m_synchronizationStateIconLabel->setToolTip(tr("Synchronization in progress"));
  if (_total > 0 && _current <= _total) {
    syncProgress = static_cast<uint32_t>(static_cast<float>(_current) /
                   static_cast<float>(_total) *
                   static_cast<float>(maxProgressBar));
    if (_total > progressActOffset && _total - _current > progressActOffset) progressAct = true;
  } else {
    syncProgress = maxProgressBar;
  }
  if (m_syncProgressBar->isHidden() && progressAct) {
    m_syncProgressBar->show();
    m_syncStatusLabel->show();
  }
  m_syncProgressBar->setValue(syncProgress);
}

void MainWindow::walletSynchronized(int _error, const QString& _error_text) {
  qobject_cast<AnimatedLabel*>(m_synchronizationStateIconLabel)->stopAnimation();
  m_synchronizationStateIconLabel->setPixmap(QIcon(":icons/synced").pixmap(96, 96));
  QString syncLabelTooltip = _error > 0 ? tr("Not synchronized") : tr("Synchronized");
  m_synchronizationStateIconLabel->setToolTip(syncLabelTooltip);
  m_syncProgressBar->hide();
}

void MainWindow::showPqConsolidationSuggestion(
    quint64 _availableInputs, quint64 _selectedInputs,
    quint64 _resultingOutputs, quint64 _fee,
    bool _automatic, bool _requiresHardwareAuthorization) {
  if (_automatic) {
    WalletAdapter::instance().consolidatePqOutputs(winId(), true);
    return;
  }

  const QString ticker =
      CurrencyAdapter::instance().getCurrencyTicker().toUpper();
  QMessageBox dialog(
      QMessageBox::Warning,
      tr("Wallet output consolidation"),
      tr("This wallet has %1 spendable outputs. A transaction can use at most %2 inputs, so a large payment may fail even when the total balance is sufficient.")
          .arg(_availableInputs)
          .arg(CryptoNote::parameters::MAX_PQ_INPUTS_PER_TX),
      QMessageBox::NoButton, this);
  QString details =
      tr("The next maintenance transaction will combine %1 inputs into %2 outputs and pay a fee of %3 %4. It sends the remaining value back to this wallet.")
          .arg(_selectedInputs)
          .arg(_resultingOutputs)
          .arg(CurrencyAdapter::instance().formatAmount(_fee))
          .arg(ticker);
  details += tr("\n\nPrivacy warning: consolidation publicly links the selected outputs as controlled by the same wallet. It does not increase your balance.");
  if (_requiresHardwareAuthorization) {
    details += tr("\n\nThis wallet is YubiKey protected. Automatic signing is disabled; the selected key must authorize this transaction.");
  }
  dialog.setInformativeText(details);

  QPushButton* consolidateButton = dialog.addButton(
      tr("Consolidate now"), QMessageBox::AcceptRole);
  QPushButton* automaticButton = nullptr;
  if (!_requiresHardwareAuthorization) {
    automaticButton = dialog.addButton(
        tr("Enable automatic consolidation"), QMessageBox::ActionRole);
  }
  QPushButton* laterButton = dialog.addButton(
      tr("Not now"), QMessageBox::RejectRole);
  dialog.setDefaultButton(consolidateButton);
  dialog.setEscapeButton(laterButton);
  dialog.exec();

  if (dialog.clickedButton() == automaticButton && automaticButton != nullptr) {
    Settings::instance().setAutoConsolidationEnabled(true);
    {
      const QSignalBlocker blocker(m_ui->m_autoConsolidationAction);
      m_ui->m_autoConsolidationAction->setChecked(true);
    }
    WalletAdapter::instance().consolidatePqOutputs(winId(), false);
  } else if (dialog.clickedButton() == consolidateButton) {
    WalletAdapter::instance().consolidatePqOutputs(winId(), false);
  } else {
    WalletAdapter::instance().dismissPqConsolidationSuggestion();
  }
}

void MainWindow::showPqConsolidationResult(
    bool _relayed, const QString& _message,
    const QString& _transactionHash, quint64 _selectedInputs,
    quint64 _resultingOutputs, quint64 _fee, bool _automatic) {
  if (!_relayed) {
    QMessageBox::warning(
        this, tr("Wallet output consolidation"), _message);
    return;
  }

  const QString summary =
      tr("Consolidation relayed: %1 inputs became %2 outputs; fee %3 %4.")
          .arg(_selectedInputs)
          .arg(_resultingOutputs)
          .arg(CurrencyAdapter::instance().formatAmount(_fee))
          .arg(CurrencyAdapter::instance().getCurrencyTicker().toUpper());
  setStatusBarText(summary);
  if (!_message.isEmpty()) {
    QMessageBox::warning(
        this, tr("Consolidation relayed with a save warning"),
        summary + tr("\n\nTransaction: %1\n\n%2")
                      .arg(_transactionHash, _message));
  } else if (!_automatic) {
    QMessageBox::information(
        this, tr("Wallet output consolidation"),
        summary + tr("\n\nTransaction: %1\n\nThe wallet will wait for confirmation before creating another consolidation transaction.")
                      .arg(_transactionHash));
  }
}

void MainWindow::setAutoConsolidation(bool _on) {
  if (!_on) {
    Settings::instance().setAutoConsolidationEnabled(false);
    return;
  }

  const QMessageBox::StandardButton answer = QMessageBox::warning(
      this, tr("Enable automatic consolidation"),
      tr("Automatic consolidation creates fee-paying self-transactions when this wallet exceeds the per-transaction input limit. Each transaction publicly links its selected outputs as controlled by the same wallet.\n\nEnable it for this wallet file?"),
      QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
  if (answer != QMessageBox::Yes) {
    const QSignalBlocker blocker(m_ui->m_autoConsolidationAction);
    m_ui->m_autoConsolidationAction->setChecked(false);
    return;
  }

  Settings::instance().setAutoConsolidationEnabled(true);
  WalletAdapter::instance().reevaluatePqConsolidation();
}

void MainWindow::walletOpened(bool _error, const QString& _error_text) {
  if (!_error) {
    const bool yubiKeyProtected = WalletAdapter::instance().isYubiKeyProtected();
    const int yubiKeyCount = yubiKeyProtected
        ? WalletAdapter::instance().yubiKeyCount() : 0;
    const bool incompleteYubiKeyMigration =
        WalletAdapter::instance().hasYubiKeyMetadata() &&
        !WalletAdapter::instance().isTrackingWallet();
    m_ui->m_noWalletFrame->hide();
    m_ui->m_closeWalletAction->setEnabled(true);
    m_ui->m_exportTrackingKeyAction->setEnabled(true);
    m_encryptionStateIconLabel->show();
    m_synchronizationStateIconLabel->show();
    m_ui->m_backupWalletAction->setEnabled(true);
    m_ui->m_showPrivateKey->setEnabled(true);
    const bool rebuildAvailable = WalletAdapter::instance().canRebuildWallet();
    m_ui->m_rescanAction->setEnabled(rebuildAvailable);
    m_ui->m_resetAction->setEnabled(rebuildAvailable);
    m_ui->m_openUriAction->setEnabled(true);
    m_ui->m_signMessageAction->setEnabled(true);
    m_ui->m_verifySignedMessageAction->setEnabled(true);
    if (!WalletAdapter::instance().isTrackingWallet() || yubiKeyProtected) {
       m_ui->m_showMnemonicSeedAction->setEnabled(true);
    }
#ifdef Q_OS_WIN
    m_ui->m_yubiKeyProtectionAction->setEnabled(
        !WalletAdapter::instance().isTrackingWallet() &&
        !yubiKeyProtected && !incompleteYubiKeyMigration);
    m_ui->m_addYubiKeyAction->setEnabled(
        yubiKeyProtected && yubiKeyCount > 0);
#endif
    m_ui->m_yubiKeyProtectionAction->setText(
        yubiKeyProtected
            ? tr("YubiKey protected spending enabled")
            : incompleteYubiKeyMigration
                ? tr("YubiKey migration incomplete")
                : tr("Enable YubiKey protected spending..."));
    encryptedFlagChanged(Settings::instance().isEncrypted());

    QList<QAction*> tabActions = m_tabActionGroup->actions();
    Q_FOREACH(auto action, tabActions) {
      action->setEnabled(true);
    }
    if (yubiKeyProtected) {
      Settings::instance().setAutoConsolidationEnabled(false);
      m_ui->m_miningAction->setEnabled(false);
      m_yubiKeyModeIconLabel->show();
      m_yubiKeyModeIconLabel->setToolTip(
          yubiKeyCount == 1
              ? tr("YubiKey protected spending. One enrolled key; add a backup YubiKey.")
              : tr("YubiKey protected spending. %1 independently usable keys enrolled.")
                    .arg(yubiKeyCount));
    } else if (incompleteYubiKeyMigration) {
      QMessageBox::critical(
          this,
          tr("YubiKey migration incomplete"),
          tr("A YubiKey sidecar exists, but this wallet file still contains its spend seed. "
             "This wallet is NOT YubiKey protected. Close the wallet, keep the current files offline until recovery is confirmed, and resolve the orphan .yubikey.json file before retrying."));
    }

    {
      const bool automaticAllowed =
          !WalletAdapter::instance().isTrackingWallet() &&
          !yubiKeyProtected;
      const QSignalBlocker blocker(m_ui->m_autoConsolidationAction);
      m_ui->m_autoConsolidationAction->setEnabled(automaticAllowed);
      m_ui->m_autoConsolidationAction->setChecked(
          automaticAllowed &&
          Settings::instance().isAutoConsolidationEnabled());
    }

    setWindowTitle(QString(tr("%1 - Discrete Wallet %2")).arg(Settings::instance().getWalletFile()).arg(Settings::instance().getVersion()));

    m_ui->m_transactionsAction->trigger();
    m_ui->m_accountFrame->setVisible(true);
    m_ui->m_transactionsFrame->show();

    checkTrackingMode();
    updateRecentActionList();

    if (Settings::instance().isTrackingMode()) {
      isTrackingMode();
    }

    if (!m_pendingPaymentRequest.isEmpty()) {
      const QString pendingPaymentRequest = m_pendingPaymentRequest;
      m_pendingPaymentRequest.clear();
      QTimer::singleShot(0, this, [this, pendingPaymentRequest]() {
        handlePaymentRequest(pendingPaymentRequest);
      });
    }

    if (yubiKeyProtected) {
      handleYubiKeyBypassFiles();
    }
    WalletAdapter::instance().autoBackup();

  } else {
    walletClosed();
  }
}

void MainWindow::walletClosed() {
  {
    const QSignalBlocker blocker(m_ui->m_autoConsolidationAction);
    m_ui->m_autoConsolidationAction->setChecked(false);
    m_ui->m_autoConsolidationAction->setEnabled(false);
  }
  m_ui->m_backupWalletAction->setEnabled(false);
  m_ui->m_encryptWalletAction->setEnabled(false);
  m_ui->m_changePasswordAction->setEnabled(false);
  m_ui->m_yubiKeyProtectionAction->setEnabled(false);
  m_ui->m_addYubiKeyAction->setEnabled(false);
  m_ui->m_closeWalletAction->setEnabled(false);
  m_ui->m_openUriAction->setEnabled(false);
  m_ui->m_exportTrackingKeyAction->setEnabled(false);
  m_ui->m_showPrivateKey->setEnabled(false);
  m_ui->m_rescanAction->setEnabled(false);
  m_ui->m_resetAction->setEnabled(false);
  m_ui->m_showMnemonicSeedAction->setEnabled(false);
  m_ui->m_signMessageAction->setEnabled(false);
  m_ui->m_verifySignedMessageAction->setEnabled(false);
  m_ui->m_lockWalletAction->setEnabled(false);
  m_ui->m_accountFrame->setVisible(false);
  m_ui->m_receiveFrame->hide();
  m_ui->m_sendFrame->hide();
  m_ui->m_transactionsFrame->hide();
  m_ui->m_addressBookFrame->hide();
  if (!m_ui->m_miningFrame->isSoloRunning()) {
    m_ui->m_noWalletFrame->show();
    m_ui->m_miningFrame->hide();
  } else {
    m_ui->m_miningFrame->show();
  }
  m_encryptionStateIconLabel->hide();
  m_trackingModeIconLabel->hide();
  m_yubiKeyModeIconLabel->hide();
  m_synchronizationStateIconLabel->hide();

  setWindowTitle(QString(tr("Discrete Wallet %1")).arg(Settings::instance().getVersion()));

  QList<QAction*> tabActions = m_tabActionGroup->actions();
  Q_FOREACH(auto action, tabActions) {
    action->setEnabled(false);
  }
  if (m_ui->m_miningFrame->isSoloRunning()) {
    m_ui->m_miningAction->setEnabled(true);
    m_ui->m_miningAction->setChecked(true);
  }
  Settings::instance().setTrackingMode(false);
  updateRecentActionList();
}

void MainWindow::checkTrackingMode() {
  Settings::instance().setTrackingMode(
      WalletAdapter::instance().isTrackingWallet() &&
      !WalletAdapter::instance().isYubiKeyProtected());
}

void MainWindow::createTrayIcon()
{
#ifdef Q_OS_WIN
    m_trayIcon = new QSystemTrayIcon(QPixmap(":images/discrete"), this);
    QString toolTip = QString(tr("Discrete Wallet %1")).arg(Settings::instance().getVersion());
    m_trayIcon->setToolTip(toolTip);
    m_trayIcon->show();
#endif
}

void MainWindow::createTrayIconMenu()
{
#ifndef Q_OS_MAC
    // return if trayIcon is unset (only on non-Mac OSes)
    if (!m_trayIcon)
        return;

    trayIconMenu = new QMenu(this);
    m_trayIcon->setContextMenu(trayIconMenu);

    connect(m_trayIcon, SIGNAL(activated(QSystemTrayIcon::ActivationReason)),
            this, SLOT(trayActivated(QSystemTrayIcon::ActivationReason)));
#endif
#ifdef Q_OS_MAC
    // Note: On Mac, the dock icon is used to provide the tray's functionality.
    MacDockIconHandler *dockIconHandler = MacDockIconHandler::instance();
    dockIconHandler->setMainWindow((QMainWindow *)this);
    trayIconMenu = dockIconHandler->dockMenu();
#endif

    // Configuration of the tray icon (or dock icon) icon menu

#ifndef Q_OS_MAC // This is built-in on Mac
    trayIconMenu->addAction(toggleHideAction);
    trayIconMenu->addSeparator();
#endif
    trayIconMenu->addAction(m_ui->m_sendAction);
    trayIconMenu->addAction(m_ui->m_receiveAction);
    trayIconMenu->addAction(m_ui->m_transactionsAction);
    trayIconMenu->addAction(m_ui->m_addressBookAction);
    trayIconMenu->addAction(m_ui->m_miningAction);
    trayIconMenu->addSeparator();
    trayIconMenu->addAction(m_ui->m_openWalletAction);
    trayIconMenu->addAction(m_ui->m_closeWalletAction);
    trayIconMenu->addSeparator();
    trayIconMenu->addAction(m_ui->actionHelp);
#ifndef Q_OS_MAC // This is built-in on Mac
    trayIconMenu->addSeparator();
    trayIconMenu->addAction(m_ui->m_exitAction);
#endif
}

void MainWindow::payTo(const QModelIndex& _index) {
  m_ui->m_sendFrame->setAddress(_index.data(AddressBookModel::ROLE_ADDRESS).toString());
  m_ui->m_sendAction->trigger();
}

#ifdef Q_OS_WIN
void MainWindow::trayActivated(QSystemTrayIcon::ActivationReason reason)
{
    if(reason == QSystemTrayIcon::Trigger)
    {
        // Click on system tray icon triggers show/hide of the main window
        toggleHidden();
    }
}
#endif

#ifdef Q_OS_WIN
void MainWindow::minimizeToTray(bool _on) {
  if (_on) {
    hide();
  } else {
    showNormal();
    activateWindow();
  }
}
#endif

void MainWindow::showNormalIfMinimized(bool fToggleHidden)
{
    if (isHidden() || isMinimized())
    {
        showNormal();
        activateWindow();
    }
    else if (isObscured(this))
    {
        raise();
        activateWindow();
    }
    else if (fToggleHidden) {
        hide();
    }
    else {
        showNormal();
        activateWindow();
    }
}

void MainWindow::toggleHidden()
{
    showNormalIfMinimized(true);
}

bool MainWindow::checkPoint(const QPoint &p, const QWidget *w)
{
    QWidget *atW = QApplication::widgetAt(w->mapToGlobal(p));
    if (!atW) return false;
    return atW->topLevelWidget() == w;
}

bool MainWindow::isObscured(QWidget *w)
{
    return !(checkPoint(QPoint(0, 0), w)
        && checkPoint(QPoint(w->width() - 1, 0), w)
        && checkPoint(QPoint(0, w->height() - 1), w)
        && checkPoint(QPoint(w->width() - 1, w->height() - 1), w)
        && checkPoint(QPoint(w->width() / 2, w->height() / 2), w));
}

}
