// Copyright (c) 2026 The Discrete developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <QApplication>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QObject>
#include <QPushButton>
#include <QThread>
#include <QTimer>

#include <atomic>
#include <condition_variable>
#include <iostream>
#include <mutex>

#include "NodeReadWorker.h"
#include "WalletOperationRunner.h"

namespace {

class Barrier {
public:
  void wait() {
    std::unique_lock<std::mutex> lock(m_mutex);
    entered.store(true);
    m_condition.wait(lock, [this] { return m_released; });
  }

  void release() {
    {
      std::lock_guard<std::mutex> lock(m_mutex);
      m_released = true;
    }
    m_condition.notify_one();
  }

  std::atomic<bool> entered{false};

private:
  std::mutex m_mutex;
  std::condition_variable m_condition;
  bool m_released = false;
};

bool require(bool condition, const char* message) {
  if (!condition) {
    std::cerr << message << '\n';
  }
  return condition;
}

template<typename Predicate>
bool waitUntil(Predicate ready, bool processEvents = true) {
  QElapsedTimer timeout;
  timeout.start();
  while (!ready() && timeout.elapsed() < 4000) {
    if (processEvents) {
      QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
    QThread::msleep(1);
  }
  return ready();
}

bool testDelayedNodeRead() {
  Barrier node;
  QObject receiver;
  QPushButton history;
  WalletGui::NodeReadWorker reads;
  bool clicked = false;
  bool timerFired = false;
  int height = 120;

  QObject::connect(&history, &QPushButton::clicked, [&] { clicked = true; });
  reads.post([&] {
    node.wait();
    QMetaObject::invokeMethod(&receiver, [&] { height = 121; }, Qt::QueuedConnection);
  });

  bool ok = require(waitUntil([&] { return node.entered.load(); }), "node read did not start");
  QTimer::singleShot(0, &history, &QPushButton::click);
  QTimer::singleShot(0, &receiver, [&] { timerFired = true; });
  ok = require(waitUntil([&] { return clicked && timerFired; }),
               "navigation and timer did not run while the node read was blocked") && ok;
  ok = require(height == 120, "incomplete node read replaced the previous status") && ok;

  node.release();
  ok = require(waitUntil([&] { return height == 121; }), "updated status was not delivered") && ok;
  reads.drain();
  return ok;
}

bool testDelayedWalletOperation(bool consolidateFirst) {
  Barrier relay;
  QObject receiver;
  QPushButton send;
  QPushButton consolidate;
  QPushButton history;
  WalletGui::WalletOperationRunner operations;
  std::atomic<int> relayCalls{0};
  std::atomic<bool> workReturned{false};
  int deliveredClicks = 0;
  int accepted = 0;
  int completed = 0;
  bool clicked = false;
  bool timerFired = false;

  const auto submit = [&] {
    ++deliveredClicks;
    if (operations.tryStart([&] {
      ++relayCalls;
      relay.wait();
      workReturned.store(true);
    }, [&] { ++completed; })) {
      ++accepted;
    }
  };
  QObject::connect(&send, &QPushButton::clicked, submit);
  QObject::connect(&consolidate, &QPushButton::clicked, submit);
  QObject::connect(&history, &QPushButton::clicked, [&] { clicked = true; });
  QPushButton& selected = consolidateFirst ? consolidate : send;
  QPushButton& other = consolidateFirst ? send : consolidate;
  selected.click();

  bool ok = require(waitUntil([&] { return relay.entered.load(); }), "wallet work did not start");
  QTimer::singleShot(0, &history, &QPushButton::click);
  QTimer::singleShot(0, &receiver, [&] { timerFired = true; });
  QTimer::singleShot(0, &selected, &QPushButton::click);
  QTimer::singleShot(0, &other, &QPushButton::click);
  ok = require(waitUntil([&] { return clicked && timerFired && deliveredClicks == 3; }),
               "navigation, timer or repeat click did not run while wallet relay was blocked") && ok;
  ok = require(operations.isBusy() && accepted == 1 && relayCalls.load() == 1 && completed == 0,
               "repeat or overlapping wallet click started another relay") && ok;

  relay.release();
  ok = require(waitUntil([&] { return workReturned.load(); }, false), "wallet work did not finish") && ok;
  selected.click();
  ok = require(operations.isBusy() && accepted == 1 && completed == 0,
               "repeat click was accepted before the GUI consumed the result") && ok;
  ok = require(waitUntil([&] { return completed == 1; }), "wallet result was not delivered") && ok;
  ok = require(!operations.isBusy() && relayCalls.load() == 1,
               "wallet operation remained busy or duplicated a relay") && ok;

  other.click();
  ok = require(waitUntil([&] { return completed == 2; }), "next wallet operation could not complete") && ok;
  ok = require(accepted == 2 && relayCalls.load() == 2, "fresh wallet request did not relay once") && ok;
  operations.waitForFinished();
  return ok;
}

bool testWalletOperationRecovery() {
  WalletGui::WalletOperationRunner operations;
  int attempts = 0;
  bool relaySucceeded = false;
  int delivered = 0;
  bool observedSuccess = false;

  const auto complete = [&] {
    ++delivered;
    observedSuccess = relaySucceeded;
  };
  bool ok = require(operations.tryStart([&] { ++attempts; }, complete),
                    "failing relay was not started");
  operations.waitForFinished();
  QCoreApplication::processEvents();
  ok = require(delivered == 1 && attempts == 1 && !observedSuccess && !operations.isBusy(),
               "draining a failed relay did not deliver exactly one failure") && ok;

  ok = require(operations.tryStart([&] {
    ++attempts;
    relaySucceeded = true;
  }, complete), "an explicit retry was not admitted") && ok;
  ok = require(waitUntil([&] { return delivered == 2; }),
               "retry result was not delivered") && ok;
  operations.waitForFinished();
  QCoreApplication::processEvents();
  ok = require(delivered == 2 && attempts == 2 && observedSuccess && !operations.isBusy(),
               "queued completion duplicated delivery or retry did not succeed exactly once") && ok;
  return ok;
}

}  // namespace

int main(int argc, char* argv[]) {
  QApplication app(argc, argv);
  bool ok = testDelayedNodeRead();
  ok = testDelayedWalletOperation(false) && ok;
  ok = testDelayedWalletOperation(true) && ok;
  ok = testWalletOperationRecovery() && ok;
  return ok ? 0 : 1;
}
