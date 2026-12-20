// Copyright (c) 2011-2015 The Cryptonote developers
// Copyright (c) 2016 The Karbowanec developers
// Copyright (c) 2026 The Discrete developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <QPointer>
#include <QApplication>
#include <QClipboard>
#include <QMessageBox>

#include "CurrencyAdapter.h"
#include "AddressBookModel.h"
#include "AddressBookFrame.h"
#include "MainWindow.h"
#include "NewAddressDialog.h"
#include "NodeAdapter.h"
#include "WalletEvents.h"
#include "AccountNumber.h"
#include "PqAddress.h"
#include "Common/StringTools.h"

#include "ui_addressbookframe.h"

namespace WalletGui {

AddressBookFrame::AddressBookFrame(QWidget* _parent) : QFrame(_parent), m_ui(new Ui::AddressBookFrame) {
  m_ui->setupUi(this);
  m_ui->m_addressBookView->setModel(&AddressBookModel::instance());
  m_ui->m_addressBookView->header()->setStretchLastSection(false);
  m_ui->m_addressBookView->header()->setSectionResizeMode(1, QHeaderView::Stretch);
  m_ui->m_addressBookView->setSortingEnabled(true);
  m_ui->m_addressBookView->sortByColumn(0, Qt::AscendingOrder);
  m_ui->m_addressBookView->setRootIsDecorated(false);

  connect(m_ui->m_addressBookView->selectionModel(), &QItemSelectionModel::currentChanged, this, &AddressBookFrame::currentAddressChanged);

  m_ui->m_addressBookView->setContextMenuPolicy(Qt::CustomContextMenu);
  connect(m_ui->m_addressBookView, SIGNAL(customContextMenuRequested(const QPoint &)), this, SLOT(onCustomContextMenu(const QPoint &)));

  contextMenu = new QMenu();
  contextMenu->addAction(QString(tr("&Pay to")), this, SLOT(payToClicked()));
  contextMenu->addAction(QString(tr("Copy &label")), this, SLOT(copyLabelClicked()));
  contextMenu->addAction(QString(tr("Copy &address")), this, SLOT(copyClicked()));
  contextMenu->addAction(QString(tr("Copy Account &Number")), this, SLOT(copyAccountNumberClicked()));
  contextMenu->addAction(QString(tr("&Edit")), this, SLOT(editClicked()));
  contextMenu->addAction(QString(tr("&Delete")), this, SLOT(deleteClicked()));
}

AddressBookFrame::~AddressBookFrame() {
}

void AddressBookFrame::onCustomContextMenu(const QPoint &point) {
  index = m_ui->m_addressBookView->indexAt(point);
  if (!index.isValid())
     return;
  contextMenu->exec(m_ui->m_addressBookView->mapToGlobal(point));
}

void AddressBookFrame::addClicked() {
  NewAddressDialog dlg(&MainWindow::instance());
  if (dlg.exec() == QDialog::Accepted) {
    QString label = dlg.getLabel();
    QString address = dlg.getAddress();
    if (!CurrencyAdapter::instance().validateAddress(address)) {
      QCoreApplication::postEvent(&MainWindow::instance(), new ShowMessageEvent(tr("Invalid address"), QtCriticalMsg));
      return;
    }

    QModelIndex contactIndex = AddressBookModel::instance().indexFromContact(label,0);
    QString contactLabel = contactIndex.data(AddressBookModel::ROLE_LABEL).toString();
    if(label == contactLabel) {
      QCoreApplication::postEvent(&MainWindow::instance(), new ShowMessageEvent(tr("Contact with such label already exists."), QtCriticalMsg));
      //label = QString(label + "%1").arg(label.toInt()+1);
      NewAddressDialog dlg(&MainWindow::instance());
      dlg.setEditLabel(label);
      dlg.setEditAddress(address);
      if (dlg.exec() == QDialog::Accepted) {
        QString label = dlg.getLabel();
        QString address = dlg.getAddress();
        if (!CurrencyAdapter::instance().validateAddress(address)) {
          QCoreApplication::postEvent(&MainWindow::instance(), new ShowMessageEvent(tr("Invalid address"), QtCriticalMsg));
          return;
        }

        QModelIndex contactIndex = AddressBookModel::instance().indexFromContact(label,0);
        QString contactLabel = contactIndex.data(AddressBookModel::ROLE_LABEL).toString();
        if(label == contactLabel) {
          QCoreApplication::postEvent(&MainWindow::instance(), new ShowMessageEvent(tr("Contact with such label already exists."), QtCriticalMsg));
          return;
        }
        AddressBookModel::instance().addAddress(label, address);
      }
      return;
    }

    AddressBookModel::instance().addAddress(label, address);
  }
}

void AddressBookFrame::editClicked() {
   NewAddressDialog dlg(&MainWindow::instance());
   dlg.setWindowTitle(QString(tr("Edit contact")));
   dlg.setEditLabel(m_ui->m_addressBookView->currentIndex().data(AddressBookModel::ROLE_LABEL).toString());
   dlg.setEditAddress(m_ui->m_addressBookView->currentIndex().data(AddressBookModel::ROLE_ADDRESS).toString());
   if (dlg.exec() == QDialog::Accepted) {
     QString label = dlg.getLabel();
     QString address = dlg.getAddress();
     if (!CurrencyAdapter::instance().validateAddress(address)) {
       QCoreApplication::postEvent(&MainWindow::instance(), new ShowMessageEvent(tr("Invalid address"), QtCriticalMsg));
       return;
     }

     QModelIndex contactIndex = AddressBookModel::instance().indexFromContact(label,0);
     QString contactLabel = contactIndex.data(AddressBookModel::ROLE_LABEL).toString();
     if(label == contactLabel) {
       QCoreApplication::postEvent(&MainWindow::instance(), new ShowMessageEvent(tr("Contact with such label already exists."), QtCriticalMsg));
       return;
     }

     AddressBookModel::instance().addAddress(label, address);

     deleteClicked();
   }
}

void AddressBookFrame::copyClicked() {
  QApplication::clipboard()->setText(m_ui->m_addressBookView->currentIndex().data(AddressBookModel::ROLE_ADDRESS).toString());
}

void AddressBookFrame::copyAccountNumberClicked() {
  QString address = m_ui->m_addressBookView->currentIndex().data(AddressBookModel::ROLE_ADDRESS).toString();
  if (address.isEmpty()) {
    return;
  }

  CryptoNote::PqAddress addr;
  if (!CryptoNote::decodePqAddress(address.toStdString(), CurrencyAdapter::instance().isTestnet(), addr)) {
    QMessageBox::information(this, tr("Account Number"), tr("Not a valid address."));
    return;
  }

  const std::string viewPubHex = Common::toHex(addr.viewPub.data(), addr.viewPub.size());
  const std::string spendPubHex = Common::toHex(addr.spendPub.data(), addr.spendPub.size());

  // Account-number fingerprint (field A) — derived from this identity's keys.
  const uint32_t fingerprint = CryptoNote::pqAccountFingerprint(
      CurrencyAdapter::instance().isTestnet(),
      addr.spendPub.data(), addr.spendPub.size(),
      addr.viewPub.data(), addr.viewPub.size());

  // Same boundary as sending to an account number, seen from the other side: the
  // node decides which coordinates come back, and this number goes on the
  // clipboard to be pasted into a withdrawal form. The round trip below catches a
  // reorg or a stale answer; it cannot catch a node that lies to both questions,
  // so an untrusted node is not asked at all.
  if (!NodeAdapter::instance().isTrustedResolver()) {
    QMessageBox::information(this, tr("Account Number"),
      tr("The connected node is not marked as trusted, so account numbers cannot be "
         "looked up. Mark it trusted in Connection settings if you trust its operator, "
         "or share the full address instead."));
    return;
  }

  auto registered = std::make_shared<bool>(false);
  auto blockHeight = std::make_shared<uint32_t>(0);
  auto txIndex = std::make_shared<uint32_t>(0);

  const QPointer<AddressBookFrame> self(this);
  NodeAdapter::instance().getPqAccount(viewPubHex, spendPubHex, *registered, *blockHeight, *txIndex,
    [this, self, registered, blockHeight, txIndex, fingerprint, viewPubHex, spendPubHex](std::error_code ec) {
      if (!self || ec == std::errc::operation_canceled) {
        return;
      }
      if (ec || !*registered) {
        QMetaObject::invokeMethod(this, [this]() {
          QMessageBox::information(this, tr("Account Number"), tr("No account number registered for this address."));
        }, Qt::QueuedConnection);
        return;
      }

      // The coordinates came from the node, and the number built from them is
      // what the user will hand out or paste into a withdrawal form. Resolve
      // them back and require the exact keys of the address we started from, so
      // that a node cannot answer with someone else's registration. Comparing
      // the full keys, not the short fingerprint: A is a failsafe against a
      // typo or a reorg, not evidence about who answered.
      auto found = std::make_shared<bool>(false);
      auto resolvedViewPubHex = std::make_shared<std::string>();
      auto resolvedSpendPubHex = std::make_shared<std::string>();
      NodeAdapter::instance().resolvePqAccount(*blockHeight, *txIndex, *found,
        *resolvedViewPubHex, *resolvedSpendPubHex,
        [this, self, found, resolvedViewPubHex, resolvedSpendPubHex, blockHeight, txIndex,
         fingerprint, viewPubHex, spendPubHex](std::error_code resolveError) {
          if (!self || resolveError == std::errc::operation_canceled) {
            return;
          }
          const bool matches = !resolveError && *found &&
            *resolvedViewPubHex == viewPubHex && *resolvedSpendPubHex == spendPubHex;
          QMetaObject::invokeMethod(this, [this, matches, blockHeight, txIndex, fingerprint]() {
            if (matches) {
              CryptoNote::AccountNumber acct{*blockHeight, *txIndex};
              QApplication::clipboard()->setText(QString::fromStdString(acct.toString(fingerprint)));
            } else {
              QMessageBox::information(this, tr("Account Number"),
                tr("The account number for this address could not be confirmed against "
                   "the chain. Nothing was copied; share the full address instead."));
            }
          }, Qt::QueuedConnection);
        });
    });
}

void AddressBookFrame::copyLabelClicked() {
  QApplication::clipboard()->setText(m_ui->m_addressBookView->currentIndex().data(AddressBookModel::ROLE_LABEL).toString());
}

void AddressBookFrame::deleteClicked() {
  int row = m_ui->m_addressBookView->currentIndex().row();
  AddressBookModel::instance().removeAddress(row);
  currentAddressChanged(m_ui->m_addressBookView->currentIndex());
}

void AddressBookFrame::payToClicked() {
  Q_EMIT payToSignal(m_ui->m_addressBookView->currentIndex());
}

void AddressBookFrame::addressDoubleClicked(const QModelIndex& _index) {
  if (!_index.isValid()) {
    return;
  }

  Q_EMIT payToSignal(_index);
}

void AddressBookFrame::currentAddressChanged(const QModelIndex& _index) {
  m_ui->m_copyAddressButton->setEnabled(_index.isValid());
  m_ui->m_deleteAddressButton->setEnabled(_index.isValid());
  m_ui->m_editAddressButton->setEnabled(_index.isValid());
}

}
