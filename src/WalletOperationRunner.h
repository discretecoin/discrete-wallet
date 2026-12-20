// Distributed under the MIT/X11 software license. See the accompanying
// COPYING file or http://www.opensource.org/licenses/mit-license.php.

#pragma once

#include <QObject>
#include <QThread>

#include <functional>
#include <utility>

namespace WalletGui {

// Calls are admitted and completed on the owning Qt thread. Keep admission
// closed until that thread has received the result, even if the worker is done.
class WalletOperationRunner : public QObject {
public:
  using Task = std::function<void()>;

  ~WalletOperationRunner() override {
    if (m_thread != nullptr) {
      m_thread->wait();
    }
  }

  bool isBusy() const {
    return m_thread != nullptr;
  }

  bool tryStart(Task work, Task complete = {}) {
    Q_ASSERT(QThread::currentThread() == thread());
    if (isBusy()) {
      return false;
    }

    auto* worker = QThread::create([work = std::move(work)]() mutable {
      work();
      work = {};
    });
    worker->setParent(this);
    m_thread = worker;
    m_complete = std::move(complete);
    connect(worker, &QThread::finished, this, [this, worker]() {
      if (m_thread == worker) {
        finish();
      }
    }, Qt::QueuedConnection);
    worker->start();
    return true;
  }

  void waitForFinished() {
    Q_ASSERT(QThread::currentThread() == thread());
    if (m_thread != nullptr) {
      finish();
    }
  }

private:
  void finish() {
    auto* worker = m_thread;
    worker->wait();
    m_thread = nullptr;
    worker->deleteLater();

    auto complete = std::exchange(m_complete, {});
    if (complete) {
      complete();
    }
  }

  QThread* m_thread = nullptr;
  Task m_complete;
};

} // namespace WalletGui
