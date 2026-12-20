// Copyright (c) 2017 The Karbowanec developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "InfoDialog.h"

#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QLocale>
#include <QTabWidget>

#include "NodeAdapter.h"
#include "CryptoNoteWrapper.h"
#include "CurrencyAdapter.h"
#include "ConnectionsModel.h"

#include "ui_infodialog.h"

namespace WalletGui {

InfoDialog::InfoDialog(QWidget* _parent) : QDialog(_parent), m_ui(new Ui::InfoDialog) {
  m_ui->setupUi(this);
  m_ui->m_connectionsView->setModel(new ConnectionsModel(this));
  connect(&NodeAdapter::instance(), &NodeAdapter::nodeStatusUpdatedSignal, this, &InfoDialog::updateStatus);
  connect(&NodeAdapter::instance(), &NodeAdapter::peerStatusUpdatedSignal, this, &InfoDialog::updateStatus);
  connect(&m_freshnessTimer, &QTimer::timeout, this, &InfoDialog::updateHeight);
  m_ui->m_connectionsView->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
  m_ui->m_connectionsView->setSortingEnabled(true);
  m_ui->m_connectionsView->sortByColumn(0, Qt::AscendingOrder);
  m_ui->m_connectionsView->header()->resizeSection(ConnectionsModel::COLUMN_STATE, 80);
  m_ui->m_connectionsView->header()->resizeSection(ConnectionsModel::COLUMN_ID, 90);
  m_ui->m_connectionsView->header()->resizeSection(ConnectionsModel::COLUMN_PORT, 45);
  m_ui->m_connectionsView->header()->resizeSection(ConnectionsModel::COLUMN_IS_INCOMING, 70);
  m_ui->m_connectionsView->header()->resizeSection(ConnectionsModel::COLUMN_HEIGHT, 50);
  m_ui->m_connectionsView->header()->resizeSection(ConnectionsModel::COLUMN_LAST_RESPONSE_HEIGHT, 50);
  m_ui->m_connectionsView->header()->resizeSection(ConnectionsModel::COLUMN_VERSION, 45);
  m_ui->m_connectionsView->setRootIsDecorated(false);

  m_ui->m_connectionsView->setContextMenuPolicy(Qt::CustomContextMenu);
  connect(m_ui->m_connectionsView, SIGNAL(customContextMenuRequested(const QPoint &)), this, SLOT(onCustomContextMenu(const QPoint &)));

  m_contextMenu = new QMenu(this);
  m_contextMenu->addAction(QString(tr("Copy &address")), this, SLOT(copyAddressClicked()));
  m_contextMenu->addAction(QString(tr("Copy &Id")), this, SLOT(copyIdClicked()));

  updateStatus();
}

InfoDialog::~InfoDialog() {
  NodeAdapter::instance().setInfoVisible(false);
}

void InfoDialog::showEvent(QShowEvent* _event) {
  QDialog::showEvent(_event);
  NodeAdapter::instance().setInfoVisible(true);
  updateHeight();
  m_freshnessTimer.start(1000);
}

void InfoDialog::hideEvent(QHideEvent* _event) {
  m_freshnessTimer.stop();
  NodeAdapter::instance().setInfoVisible(false);
  QDialog::hideEvent(_event);
}

void InfoDialog::onCustomContextMenu(const QPoint &point) {
  m_index = m_ui->m_connectionsView->indexAt(point);
  if (!m_index.isValid())
     return;
  m_contextMenu->exec(m_ui->m_connectionsView->mapToGlobal(point));
}

void InfoDialog::updateStatus() {
  quint64 Connections = NodeAdapter::instance().getPeerCount();
  quint64 Outgoing =    NodeAdapter::instance().getOutgoingConnectionsCount();
  quint64 Incoming =    NodeAdapter::instance().getIncomingConnectionsCount();
  m_ui->m_connections->setText(QString(tr("%1 (Outgoing: %2, Incoming: %3)")).arg(Connections).arg(Outgoing).arg(Incoming));

  quint64 whitePeerList = NodeAdapter::instance().getWhitePeerlistSize();
  quint64 greyPeerList = NodeAdapter::instance().getGreyPeerlistSize();
  m_ui->m_peerList->setText(QString(tr("White: %1, Grey: %2")).arg(whitePeerList).arg(greyPeerList));

  updateHeight();
  if (NodeAdapter::instance().infoStatusAge() < 0) {
    return;
  }

  const QDateTime blockTime = NodeAdapter::instance().getLastLocalBlockTimestamp();
  m_ui->m_blockTime->setText(QString(tr("%1")).arg(QLocale(QLocale::English).toString(blockTime, "dd.MM.yyyy, HH:mm:ss UTC")));

  quint64 difficulty = NodeAdapter::instance().getDifficulty();
  m_ui->m_difficulty->setText(QString(tr("%1")).arg(difficulty));

  quint64 txCount = NodeAdapter::instance().getTxCount();
  m_ui->m_txCount->setText(QString(tr("%1")).arg(txCount));

  quint64 txPoolSize = NodeAdapter::instance().getTxPoolSize();
  m_ui->m_txPoolSize->setText(QString(tr("%1")).arg(txPoolSize));

  quint64 altBlocks = NodeAdapter::instance().getAltBlocksCount();
  m_ui->m_altBlocksCount->setText(QString(tr("%1")).arg(altBlocks));

  quint64 coinsInCirculation = NodeAdapter::instance().getAlreadyGeneratedCoins();
  m_ui->m_alreadyGeneratedCoins->setText(QString(tr("%1 %2")).arg(CurrencyAdapter::instance().formatAmount(coinsInCirculation)).arg(CurrencyAdapter::instance().getCurrencyTicker()));
}

void InfoDialog::updateHeight() {
  const auto& node = NodeAdapter::instance();
  const qint64 age = node.infoStatusAge();
  if (age < 0) {
    m_ui->m_height->setText(tr("Updating\u2026"));
    return;
  }
  const quint64 knownHeight = node.getLastKnownBlockHeight();
  const quint64 localHeight = node.getLastLocalBlockHeight();
  const QString height = tr("Known: %1, Local: %2").arg(knownHeight).arg(localHeight);
  m_ui->m_height->setText(age > 5000 ? tr("%1 (%2)").arg(height, tr("Status may be out of date")) : height);
}

void InfoDialog::copyAddressClicked() {
  QApplication::clipboard()->setText(QString("%1:%2").arg(m_ui->m_connectionsView->currentIndex().data(ConnectionsModel::ROLE_HOST).toString()).arg(m_ui->m_connectionsView->currentIndex().data(ConnectionsModel::ROLE_PORT).toString()));
}

void InfoDialog::copyIdClicked() {
  QApplication::clipboard()->setText(m_ui->m_connectionsView->currentIndex().data(ConnectionsModel::ROLE_ID).toString());
}

}
