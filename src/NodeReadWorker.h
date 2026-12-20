// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#pragma once

#include <functional>
#include <future>
#include <memory>
#include <utility>

#include <QEventLoop>
#include <QPointer>
#include <QThread>

namespace WalletGui {

class NodeReadWorker {
public:
  NodeReadWorker() : m_receiver(new QObject) {
    m_receiver->moveToThread(&m_thread);
    QObject::connect(&m_thread, &QThread::finished, m_receiver, &QObject::deleteLater);
    m_thread.start();
  }

  ~NodeReadWorker() {
    m_thread.quit();
    m_thread.wait();
  }

  void post(std::function<void()> _task) {
    QMetaObject::invokeMethod(m_receiver, std::move(_task), Qt::QueuedConnection);
  }

  void drain() {
    QEventLoop waitLoop;
    const QPointer<QEventLoop> target(&waitLoop);
    auto marker = std::make_shared<std::promise<void>>();
    auto future = marker->get_future();
    post([this, marker, target] {
      QMetaObject::invokeMethod(&m_thread, [target] {
        if (target) {
          target->quit();
        }
      }, Qt::QueuedConnection);
      marker->set_value();
    });
    waitLoop.exec(QEventLoop::ExcludeUserInputEvents);
    // Qt may have already left the application event loop at shutdown.
    future.wait();
  }

private:
  QThread m_thread;
  QObject* m_receiver;
};

} // namespace WalletGui
