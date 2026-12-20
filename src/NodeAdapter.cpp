// Copyright (c) 2011-2015 The Cryptonote developers
// Copyright (c) 2016-2022 The Karbowanec developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <limits>

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QTimer>
#include <QUrl>

#include <boost/filesystem.hpp>
#include <boost/program_options.hpp>

#include "CryptoNoteCore/CoreConfig.h"
#include "crypto/crypto.h"
#include "CurrencyAdapter.h"
#include "LoggerAdapter.h"
#include "NodeAdapter.h"
#include "P2p/NetNodeConfig.h"
#include "Settings.h"
#include "Wallet/WalletErrors.h"

namespace WalletGui {

namespace {

std::vector<std::string> convertStringListToVector(const QStringList& list) {
  std::vector<std::string> result;
  Q_FOREACH (const QString& item, list) {
    result.push_back(item.toStdString());
  }

  return result;
}

struct AccountRegistration {
  bool registered = false;
  uint32_t blockHeight = 0;
  uint32_t txIndex = 0;
};

struct AccountResolution {
  bool found = false;
  std::string viewPubHex;
  std::string spendPubHex;
};

template<class Result, class Lookup, class Completion>
void postLookup(NodeReadWorker& worker, QObject& receiver, Node& node, Lookup lookup, Completion complete) {
  worker.post([&receiver, &node, lookup = std::move(lookup), complete = std::move(complete)] {
    auto result = std::make_shared<Result>();
    const auto deliver = [&receiver, result, complete](std::error_code error) {
      QMetaObject::invokeMethod(&receiver, [result, complete, error] {
        complete(error, *result);
      }, Qt::QueuedConnection);
    };
    try {
      lookup(node, *result, deliver);
    } catch (const std::system_error& error) {
      deliver(error.code());
    } catch (const std::exception&) {
      deliver(make_error_code(CryptoNote::error::INTERNAL_WALLET_ERROR));
    }
  });
}

}

class InProcessNodeInitializer : public QObject {
  Q_OBJECT
  Q_DISABLE_COPY(InProcessNodeInitializer)

Q_SIGNALS:
  void nodeInitCompletedSignal();
  void nodeInitFailedSignal(int _errorCode);
  void nodeDeinitCompletedSignal();

public:
  InProcessNodeInitializer(QObject* _parent = nullptr) {
  }

  ~InProcessNodeInitializer() {
  }

  void start(Node** _node, const CryptoNote::Currency* currency,  INodeCallback* _callback, Logging::LoggerManager* _loggerManager,
    const CryptoNote::CoreConfig& _coreConfig, const CryptoNote::NetNodeConfig& _netNodeConfig, const CryptoNote::RpcServerConfig& _rpcServerConfig) {
    (*_node) = createInprocessNode(*currency, *_loggerManager, _coreConfig, _netNodeConfig, _rpcServerConfig, *_callback);
    try {
      (*_node)->init([this](std::error_code _err) {
          if (_err) {
            Q_EMIT nodeInitFailedSignal(_err.value());
            QCoreApplication::processEvents();
            return;
          }

          Q_EMIT nodeInitCompletedSignal();
          QCoreApplication::processEvents();
        });
    } catch (std::runtime_error& err) {
      Q_EMIT nodeInitFailedSignal(CryptoNote::error::INTERNAL_WALLET_ERROR);
      QCoreApplication::processEvents();
      return;
    }

    delete *_node;
    *_node = nullptr;
    Q_EMIT nodeDeinitCompletedSignal();
  }

  void stop(Node** _node) {
    Q_CHECK_PTR(*_node);
    (*_node)->deinit();
  }
};

NodeAdapter& NodeAdapter::instance() {
  static NodeAdapter inst;
  return inst;
}

NodeAdapter::NodeAdapter() : QObject(), m_node(nullptr), m_nodeInitializerThread(), m_nodeInitializer(new InProcessNodeInitializer) {
  m_nodeInitializer->moveToThread(&m_nodeInitializerThread);
  connect(&m_statusTimer, &QTimer::timeout, this, [this] {
    requestStatusRefresh();
    if (m_infoVisible && getNodeType() == NodeType::IN_PROCESS) {
      requestPeerRefresh();
    }
  });

  qRegisterMetaType<CryptoNote::CoreConfig>("CryptoNote::CoreConfig");
  qRegisterMetaType<CryptoNote::NetNodeConfig>("CryptoNote::NetNodeConfig");
  qRegisterMetaType<CryptoNote::RpcServerConfig>("CryptoNote::RpcServerConfig");
  qRegisterMetaType<Logging::LoggerManager*>("Logging::LoggerManager*");

  connect(m_nodeInitializer, &InProcessNodeInitializer::nodeInitCompletedSignal, this, &NodeAdapter::nodeInitCompletedSignal, Qt::QueuedConnection);
  connect(this, &NodeAdapter::initNodeSignal, m_nodeInitializer, &InProcessNodeInitializer::start, Qt::QueuedConnection);
  connect(this, &NodeAdapter::deinitNodeSignal, m_nodeInitializer, &InProcessNodeInitializer::stop, Qt::QueuedConnection);
}

NodeAdapter::~NodeAdapter() = default;

quintptr NodeAdapter::getPeerCount() {
  return m_peerStatus.peerCount;
}

CryptoNote::IWalletLegacy* NodeAdapter::createWallet() const {
  Q_CHECK_PTR(m_node);
  return m_node->createWallet();
}

bool NodeAdapter::isTrustedResolver() const {
  return !m_stopping && m_node != nullptr && m_node->isTrustedResolver();
}

NodeType NodeAdapter::getNodeType() const {
  return m_stopping || m_node == nullptr ? NodeType::UNKNOWN : m_node->getNodeType();
}

bool NodeAdapter::init() {
  Q_ASSERT(m_node == nullptr);
  m_stopping = false;

  QString connection = Settings::instance().getConnection();

  if(connection.compare("embedded") == 0) {

    LoggerAdapter::instance().log("Initializing embedded node...");
    m_node = nullptr;
    return initInProcessNode();

  } else if(connection.compare("local") == 0) {

    LoggerAdapter::instance().log("Initializing with local node...");
    QUrl localNodeUrl = QUrl::fromUserInput(QString("127.0.0.1:%1").arg(Settings::instance().getCurrentLocalDaemonPort()));
    m_node = createRpcNode(CurrencyAdapter::instance().getCurrency(), *this, LoggerAdapter::instance().getLoggerManager(), localNodeUrl.host().toStdString(), localNodeUrl.port(), false, false);
    QTimer initTimer;
    initTimer.setInterval(3000);
    initTimer.setSingleShot(true);
    initTimer.start();
    m_node->init([this](std::error_code _err) {
      Q_UNUSED(_err);
    });
    QEventLoop waitLoop;
    connect(&initTimer, &QTimer::timeout, &waitLoop, &QEventLoop::quit);
    connect(this, &NodeAdapter::peerCountUpdatedSignal, &waitLoop, &QEventLoop::quit);
    connect(this, &NodeAdapter::localBlockchainUpdatedSignal, &waitLoop, &QEventLoop::quit);
    waitLoop.exec();
    if (initTimer.isActive()) {
      initTimer.stop();
      startStatusUpdates();
      Q_EMIT nodeInitCompletedSignal();
      return true;
    }

  } else if(connection.compare("remote") == 0) {

    LoggerAdapter::instance().log("Initializing with remote node...");
    const NodeSetting nodeSetting = Settings::instance().getCurrentRemoteNode();
    m_node = createRpcNode(CurrencyAdapter::instance().getCurrency(), *this, LoggerAdapter::instance().getLoggerManager(), nodeSetting.host.toStdString(), nodeSetting.port, nodeSetting.ssl, nodeSetting.trusted);
    QTimer initTimer;
    initTimer.setInterval(3000);
    initTimer.setSingleShot(true);
    initTimer.start();
    m_node->init([this](std::error_code _err) {
      Q_UNUSED(_err);
    });
    QEventLoop waitLoop;
    connect(&initTimer, &QTimer::timeout, &waitLoop, &QEventLoop::quit);
    connect(this, &NodeAdapter::peerCountUpdatedSignal, &waitLoop, &QEventLoop::quit);
    connect(this, &NodeAdapter::localBlockchainUpdatedSignal, &waitLoop, &QEventLoop::quit);
    waitLoop.exec();
    if (initTimer.isActive()) {
      initTimer.stop();
      startStatusUpdates();
      Q_EMIT nodeInitCompletedSignal();
      return true;
    }

  } else {

    LoggerAdapter::instance().log("Trying to connect to local daemon...");
    QUrl localNodeUrl = QUrl::fromUserInput(QString("127.0.0.1:%1").arg(CryptoNote::RPC_DEFAULT_PORT));
    m_node = createRpcNode(CurrencyAdapter::instance().getCurrency(), *this, LoggerAdapter::instance().getLoggerManager(), localNodeUrl.host().toStdString(), localNodeUrl.port(), false, false);
    QTimer initTimer;
    initTimer.setInterval(3000);
    initTimer.setSingleShot(true);
    initTimer.start();
    m_node->init([this](std::error_code _err) {
      Q_UNUSED(_err);
    });
    QEventLoop waitLoop;
    connect(&initTimer, &QTimer::timeout, &waitLoop, &QEventLoop::quit);
    connect(this, &NodeAdapter::peerCountUpdatedSignal, &waitLoop, &QEventLoop::quit);
    connect(this, &NodeAdapter::localBlockchainUpdatedSignal, &waitLoop, &QEventLoop::quit);
    waitLoop.exec();
    if (initTimer.isActive()) {
      initTimer.stop();
      startStatusUpdates();
      Q_EMIT nodeInitCompletedSignal();
      return true;
    }
    delete m_node;
    m_node = nullptr;
    LoggerAdapter::instance().log("Attempt connecting to local daemon timed out, launching builtin node...");
    return initInProcessNode();

  }

  startStatusUpdates();
  return true;
}

quint64 NodeAdapter::getLastKnownBlockHeight() const {
  return m_status.knownHeight;
}

quint64 NodeAdapter::getLastLocalBlockHeight() const {
  return m_status.header.index;
}

QDateTime NodeAdapter::getLastLocalBlockTimestamp() const {
  return m_status.initialized ? QDateTime::fromSecsSinceEpoch(m_status.header.timestamp, Qt::UTC) : QDateTime();
}

quint64 NodeAdapter::getDifficulty() {
  return m_status.difficulty;
}

quint64 NodeAdapter::getTxCount() {
  return m_status.txCount;
}

quint64 NodeAdapter::getTxPoolSize() {
  return m_status.txPoolSize;
}

quint64 NodeAdapter::getAltBlocksCount() {
  return m_status.altBlocksCount;
}

bool NodeAdapter::isFinalityForkActive() {
  return m_status.finalityForkActive;
}

quint64 NodeAdapter::getConnectionsCount() {
  return m_connectionCount.load();
}

quint64 NodeAdapter::getOutgoingConnectionsCount() {
  return m_peerStatus.outgoingConnectionsCount;
}

quint64 NodeAdapter::getIncomingConnectionsCount() {
  return m_peerStatus.incomingConnectionsCount;
}

quint64 NodeAdapter::getWhitePeerlistSize() {
  return m_peerStatus.whitePeerlistSize;
}

quint64 NodeAdapter::getGreyPeerlistSize() {
  return m_peerStatus.greyPeerlistSize;
}

quint64 NodeAdapter::getMinimalFee() const {
  return m_status.initialized ? m_status.minimumFee : CurrencyAdapter::instance().getMinimumFee();
}

quint64 NodeAdapter::getCurrentMinimalFee() const {
  Q_CHECK_PTR(m_node);
  return m_node->getMinimalFee();
}

CryptoNote::BlockHeaderInfo NodeAdapter::getLastLocalBlockHeaderInfo() {
  Q_CHECK_PTR(m_node);
  return m_node->getLastLocalBlockHeaderInfo();
}

uint8_t NodeAdapter::getCurrentBlockMajorVersion() {
  return m_status.header.majorVersion;
}

quint64 NodeAdapter::getAlreadyGeneratedCoins() {
  return m_status.alreadyGeneratedCoins;
}

const std::vector<CryptoNote::p2pConnection>& NodeAdapter::getConnections() const {
  return m_peerStatus.connections;
}

void NodeAdapter::setInfoVisible(bool _visible) {
  if (_visible == m_infoVisible) {
    return;
  }
  m_infoVisible = _visible;
  if (m_statusRunning) {
    m_statusTimer.start(m_infoVisible ? 1000 : 15000);
    if (m_infoVisible) {
      requestStatusRefresh();
      requestPeerRefresh();
    }
  }
}

qint64 NodeAdapter::infoStatusAge() const {
  return m_infoStatusAge.isValid() ? m_infoStatusAge.elapsed() : -1;
}

void NodeAdapter::startStatusUpdates() {
  m_statusRunning = true;
  m_statusTimer.start(m_infoVisible ? 1000 : 15000);
  requestStatusRefresh();
  requestPeerRefresh();
}

void NodeAdapter::stopStatusUpdates() {
  m_statusTimer.stop();
  m_statusRunning = false;
  ++m_statusGeneration;
  m_statusInFlight = false;
  m_statusPending = false;
  m_peersInFlight = false;
  m_peersPending = false;
  m_status = {};
  m_peerStatus = {};
  m_infoStatusAge.invalidate();
  m_connectionCount.store(0);

  // Finish calls that borrowed the node before its owner begins shutdown.
  // Keep processing GUI events while an outstanding Core read finishes.
  m_statusReader.drain();
}

void NodeAdapter::requestStatusRefresh() {
  if (!m_statusRunning) {
    return;
  }
  if (m_statusInFlight) {
    m_statusPending = true;
    return;
  }
  m_statusInFlight = true;
  auto* node = m_node;
  const auto generation = m_statusGeneration;
  const bool includeDetails = m_infoVisible;
  const auto previous = m_status;
  m_statusReader.post([this, node, generation, includeDetails, previous] {
    std::optional<Status> status;
    try {
      auto next = previous;
      next.header = node->getLastLocalBlockHeaderInfo();
      next.knownHeight = node->getLastKnownBlockHeight();
      const bool embedded = node->getNodeType() == NodeType::IN_PROCESS;
      // Before the first peer, the embedded protocol has no observed height.
      // InProcessNode subtracts one from that unsigned zero.
      if (embedded && next.knownHeight == std::numeric_limits<uint32_t>::max()) {
        next.knownHeight = next.header.index;
      }
      const bool tipChanged = !previous.initialized || next.header.hash != previous.header.hash;
      if (tipChanged || !embedded) {
        next.minimumFee = node->getMinimalFee();
        next.difficulty = node->getDifficulty();
      }
      next.finalityForkActive = node->isFinalityForkActive();
      if (includeDetails) {
        next.txCount = node->getTxCount();
        next.txPoolSize = node->getTxPoolSize();
        next.altBlocksCount = node->getAltBlocksCount();
        next.alreadyGeneratedCoins = node->getAlreadyGeneratedCoins();
      }
      // The header can advance during the read. Let the next notification or
      // poll refresh it instead of publishing fields from different tips.
      if (next.header.hash == node->getLastLocalBlockHeaderInfo().hash) {
        next.initialized = true;
        status = std::move(next);
      }
    } catch (const std::exception&) {
      // Keep the last snapshot until the node can answer a full read.
    }
    QMetaObject::invokeMethod(this, [this, generation, includeDetails, status = std::move(status)]() mutable {
      applyStatus(std::move(status), generation, includeDetails);
    }, Qt::QueuedConnection);
  });
}

void NodeAdapter::applyStatus(std::optional<Status> _status, quint64 _generation, bool _includesInfo) {
  if (_generation != m_statusGeneration) {
    return;
  }
  m_statusInFlight = false;
  if (_status) {
    const bool localChanged = !m_status.initialized || _status->header.hash != m_status.header.hash;
    const bool knownChanged = !m_status.initialized || _status->knownHeight != m_status.knownHeight;
    const bool finalityChanged = _status->finalityForkActive != m_status.finalityForkActive;
    m_status = std::move(*_status);
    if (_includesInfo) {
      m_infoStatusAge.start();
    }
    if (localChanged) {
      Q_EMIT localBlockchainUpdatedSignal(m_status.header.index);
    }
    if (knownChanged) {
      Q_EMIT lastKnownBlockHeightUpdatedSignal(m_status.knownHeight);
      if (m_infoVisible) {
        requestPeerRefresh();
      }
    }
    if (finalityChanged) {
      Q_EMIT finalityForkStateChangedSignal(m_status.finalityForkActive);
    }
    Q_EMIT nodeStatusUpdatedSignal();
  }
  if (m_statusPending) {
    m_statusPending = false;
    requestStatusRefresh();
  }
}

void NodeAdapter::requestPeerRefresh() {
  if (!m_statusRunning) {
    return;
  }
  if (m_peersInFlight) {
    m_peersPending = true;
    return;
  }
  m_peersInFlight = true;
  auto* node = m_node;
  const auto generation = m_statusGeneration;
  const bool includeDetails = m_infoVisible;
  m_statusReader.post([this, node, generation, includeDetails] {
    const auto deliver = [this, generation](std::optional<NodePeerStatus> status) {
      QMetaObject::invokeMethod(this, [this, generation, status = std::move(status)]() mutable {
        applyPeerStatus(std::move(status), generation);
      }, Qt::QueuedConnection);
    };
    try {
      node->requestPeerStatus(includeDetails, deliver);
    } catch (const std::exception&) {
      deliver(std::nullopt);
    }
  });
}

void NodeAdapter::applyPeerStatus(std::optional<NodePeerStatus> _status, quint64 _generation) {
  if (_generation != m_statusGeneration) {
    return;
  }
  m_peersInFlight = false;
  if (_status) {
    const bool countChanged = _status->peerCount != m_peerStatus.peerCount ||
      _status->connectionsCount != m_peerStatus.connectionsCount;
    m_peerStatus = std::move(*_status);
    m_connectionCount.store(m_peerStatus.connectionsCount);
    if (countChanged) {
      Q_EMIT peerCountUpdatedSignal(m_peerStatus.peerCount);
    }
    Q_EMIT peerStatusUpdatedSignal();
  }
  if (m_peersPending) {
    m_peersPending = false;
    requestPeerRefresh();
  }
}

bool NodeAdapter::startMining(const CryptoPQ::KemPublicKey& viewPub, const CryptoPQ::DsaPublicKey& spendPub, const CryptoPQ::DsaSecretKey& spendSk, size_t threadCount) {
  Q_CHECK_PTR(m_node);
  return m_node->startMining(viewPub, spendPub, spendSk, threadCount);
}

bool NodeAdapter::stopMining() {
  Q_CHECK_PTR(m_node);
  return m_node->stopMining();
}

bool NodeAdapter::isMining() {
  Q_CHECK_PTR(m_node);
  return m_node->isMining();
}

quint64 NodeAdapter::getHashRate() {
  Q_CHECK_PTR(m_node);
  return m_node->getHashRate();
}


void NodeAdapter::peerCountUpdated(Node& _node, size_t _count) {
  QMetaObject::invokeMethod(this, [this, node = &_node, _count] {
    if (m_stopping || node != m_node) {
      return;
    }
    if (m_statusRunning) {
      requestPeerRefresh();
    } else {
      Q_EMIT peerCountUpdatedSignal(_count);
    }
  }, Qt::QueuedConnection);
}

void NodeAdapter::localBlockchainUpdated(Node& _node, uint64_t _height) {
  QMetaObject::invokeMethod(this, [this, node = &_node, _height] {
    if (m_stopping || node != m_node) {
      return;
    }
    if (m_statusRunning) {
      requestStatusRefresh();
    } else {
      Q_EMIT localBlockchainUpdatedSignal(_height);
    }
  }, Qt::QueuedConnection);
}

void NodeAdapter::blockFoundByMiner(Node& _node, uint64_t _reward) {
  Q_UNUSED(_node);
  Q_EMIT blockFoundByMinerSignal(_reward);
}

void NodeAdapter::lastKnownBlockHeightUpdated(Node& _node, uint64_t _height) {
  QMetaObject::invokeMethod(this, [this, node = &_node, _height] {
    if (m_stopping || node != m_node) {
      return;
    }
    if (m_statusRunning) {
      requestStatusRefresh();
    } else {
      Q_EMIT lastKnownBlockHeightUpdatedSignal(_height);
    }
  }, Qt::QueuedConnection);
}

void NodeAdapter::connectionStatusUpdated(bool _connected) {
  Q_EMIT connectionStatusUpdatedSignal(_connected);
}

void NodeAdapter::poolChanged(Node& _node) {
  Q_EMIT poolChangedSignal();
}

bool NodeAdapter::initInProcessNode() {
  Q_ASSERT(m_node == nullptr);
  m_nodeInitializerThread.start();
  CryptoNote::CoreConfig coreConfig = makeCoreConfig();
  CryptoNote::NetNodeConfig netNodeConfig = makeNetNodeConfig();
  CryptoNote::RpcServerConfig rpcServerConfig = makeRpcServerConfig();
  QEventLoop waitLoop;
  connect(m_nodeInitializer, &InProcessNodeInitializer::nodeInitCompletedSignal, &waitLoop, &QEventLoop::quit);
  connect(m_nodeInitializer, &InProcessNodeInitializer::nodeInitFailedSignal, &waitLoop, &QEventLoop::exit);
  Q_EMIT initNodeSignal(&m_node, &CurrencyAdapter::instance().getCurrency(), this, &LoggerAdapter::instance().getLoggerManager(), coreConfig, netNodeConfig, rpcServerConfig);
  if (waitLoop.exec() != 0) {
    return false;
  }

  startStatusUpdates();
  return true;
}

void NodeAdapter::deinit() {
  if (!m_stopping && m_node != nullptr) {
    m_stopping = true;
    stopStatusUpdates();
    if (m_nodeInitializerThread.isRunning()) {
      QEventLoop waitLoop;
      connect(m_nodeInitializer, &InProcessNodeInitializer::nodeDeinitCompletedSignal, &waitLoop, &QEventLoop::quit, Qt::QueuedConnection);
      m_nodeInitializer->stop(&m_node);
      waitLoop.exec(QEventLoop::ExcludeUserInputEvents);
      m_nodeInitializerThread.quit();
      m_nodeInitializerThread.wait();
    } else {
      delete m_node;
      m_node = nullptr;
    }
  }
}

CryptoNote::CoreConfig NodeAdapter::makeCoreConfig() const {
  CryptoNote::CoreConfig config;
  boost::program_options::variables_map options;
  boost::any dataDir = std::string(Settings::instance().getDataDir().absolutePath().toLocal8Bit().data());
  options.insert(std::make_pair("data-dir", boost::program_options::variable_value(dataDir, false)));
  config.init(options);
  return config;
}

CryptoNote::NetNodeConfig NodeAdapter::makeNetNodeConfig() const {
  CryptoNote::NetNodeConfig config;
  boost::program_options::variables_map options;
  boost::any p2pBindIp = Settings::instance().getP2pBindIp().toStdString();
  boost::any p2pBindPort = static_cast<uint16_t>(Settings::instance().getP2pBindPort());
  boost::any p2pExternalPort = static_cast<uint16_t>(Settings::instance().getP2pExternalPort());
  boost::any p2pAllowLocalIp = Settings::instance().hasAllowLocalIpOption();
  boost::any dataDir = std::string(Settings::instance().getDataDir().absolutePath().toLocal8Bit().data());
  boost::any hideMyPort = Settings::instance().hasHideMyPortOption();
  boost::any connectionsCount = static_cast<uint32_t>(Settings::instance().getConnectionsCount());
  options.insert(std::make_pair("p2p-bind-ip", boost::program_options::variable_value(p2pBindIp, false)));
  options.insert(std::make_pair("p2p-bind-port", boost::program_options::variable_value(p2pBindPort, false)));
  options.insert(std::make_pair("p2p-external-port", boost::program_options::variable_value(p2pExternalPort, false)));
  options.insert(std::make_pair("allow-local-ip", boost::program_options::variable_value(p2pAllowLocalIp, false)));
  options.insert(std::make_pair("connections", boost::program_options::variable_value(connectionsCount, false)));
  std::vector<std::string> peerList = convertStringListToVector(Settings::instance().getPeers());
  if (!peerList.empty()) {
    options.insert(std::make_pair("add-peer", boost::program_options::variable_value(peerList, false)));
  }

  std::vector<std::string> priorityNodeList = convertStringListToVector(Settings::instance().getPriorityNodes());
  if (!priorityNodeList.empty()) {
    options.insert(std::make_pair("add-priority-node", boost::program_options::variable_value(priorityNodeList, false)));
  }

  std::vector<std::string> exclusiveNodeList = convertStringListToVector(Settings::instance().getExclusiveNodes());
  if (!exclusiveNodeList.empty()) {
    options.insert(std::make_pair("add-exclusive-node", boost::program_options::variable_value(exclusiveNodeList, false)));
  }

  std::vector<std::string> seedNodeList = convertStringListToVector(Settings::instance().getSeedNodes());
  if (!seedNodeList.empty()) {
    options.insert(std::make_pair("seed-node", boost::program_options::variable_value(seedNodeList, false)));
  }

  QString connection = Settings::instance().getConnection();

  if(connection.compare("remote") == 0) {
      options.insert(std::make_pair("hide-my-port", boost::program_options::variable_value(hideMyPort, true)));
  } else {
      options.insert(std::make_pair("hide-my-port", boost::program_options::variable_value(hideMyPort, false)));
  }

  options.insert(std::make_pair("data-dir", boost::program_options::variable_value(dataDir, false)));
  config.init(options);
  config.setTestnet(Settings::instance().isTestnet());
  return config;
}

CryptoNote::RpcServerConfig NodeAdapter::makeRpcServerConfig() const {
  CryptoNote::RpcServerConfig config;
  boost::filesystem::path dataDir = std::string(Settings::instance().getDataDir().absolutePath().toLocal8Bit().data());
  config.setDataDir(dataDir.string());
  boost::program_options::variables_map options;
  boost::any rpcBindIp = Settings::instance().getRpcBindIp().toStdString();
  boost::any rpcBindPort = static_cast<uint16_t>(Settings::instance().getRpcBindPort());

  options.insert(std::make_pair("rpc-bind-ip", boost::program_options::variable_value(rpcBindIp, false)));
  options.insert(std::make_pair("rpc-bind-port", boost::program_options::variable_value(rpcBindPort, false)));

  // dummy defaults
  std::string dummy = "", cors = "*";
  uint16_t sslport = CryptoNote::RPC_DEFAULT_SSL_PORT;
  bool no = false;
  options.insert(std::make_pair("rpc-bind-ssl-port", boost::program_options::variable_value(sslport, false)));
  options.insert(std::make_pair("rpc-bind-ssl-enable", boost::program_options::variable_value(no, false)));
  options.insert(std::make_pair("rpc-chain-file", boost::program_options::variable_value(dummy, false)));
  options.insert(std::make_pair("rpc-key-file", boost::program_options::variable_value(dummy, false)));
  options.insert(std::make_pair("rpc-bind-ssl-enable", boost::program_options::variable_value(dummy, false)));
  options.insert(std::make_pair("enable-cors", boost::program_options::variable_value(cors, false)));
  options.insert(std::make_pair("contact", boost::program_options::variable_value(dummy, false)));
  options.insert(std::make_pair("fee-address", boost::program_options::variable_value(dummy, false)));
  options.insert(std::make_pair("fee-amount", boost::program_options::variable_value(dummy, false)));
  options.insert(std::make_pair("view-key", boost::program_options::variable_value(dummy, false)));

  options.insert(std::make_pair("restricted-rpc", boost::program_options::variable_value(Settings::instance().hasRestrictedRpc(), false)));

  config.init(options);

  return config;
}

bool NodeAdapter::isOffline() {
  return getConnectionsCount() == 0;
}

CryptoNote::INode* NodeAdapter::getNode() {
  Q_CHECK_PTR(m_node);
  return m_node->getNode();
}

System::Dispatcher &NodeAdapter::getDispatcher() {
  return m_node->getDispatcher();
}

void NodeAdapter::getPqAccount(const std::string& viewPubHex, const std::string& spendPubHex, bool& registered,
                               uint32_t& blockHeight, uint32_t& txIndex, const std::function<void(std::error_code)>& callback) {
  if (!m_statusRunning) {
    callback(std::make_error_code(std::errc::operation_canceled));
    return;
  }
  const auto generation = m_statusGeneration;
  postLookup<AccountRegistration>(m_statusReader, *this, *m_node,
    [viewPubHex, spendPubHex](Node& node, AccountRegistration& result, const auto& done) {
      node.getPqAccount(viewPubHex, spendPubHex, result.registered, result.blockHeight, result.txIndex, done);
    },
    [this, generation, &registered, &blockHeight, &txIndex, callback](std::error_code error, const AccountRegistration& result) {
      if (generation == m_statusGeneration) {
        registered = result.registered;
        blockHeight = result.blockHeight;
        txIndex = result.txIndex;
        callback(error);
      } else {
        callback(std::make_error_code(std::errc::operation_canceled));
      }
    });
}

void NodeAdapter::resolvePqAccount(uint32_t blockHeight, uint32_t txIndex, bool& found,
                                   std::string& viewPubHex, std::string& spendPubHex, const std::function<void(std::error_code)>& callback) {
  if (!m_statusRunning) {
    callback(std::make_error_code(std::errc::operation_canceled));
    return;
  }
  const auto generation = m_statusGeneration;
  postLookup<AccountResolution>(m_statusReader, *this, *m_node,
    [blockHeight, txIndex](Node& node, AccountResolution& result, const auto& done) {
      node.resolvePqAccount(blockHeight, txIndex, result.found, result.viewPubHex, result.spendPubHex, done);
    },
    [this, generation, &found, &viewPubHex, &spendPubHex, callback](std::error_code error, const AccountResolution& result) {
      if (generation == m_statusGeneration) {
        found = result.found;
        viewPubHex = result.viewPubHex;
        spendPubHex = result.spendPubHex;
        callback(error);
      } else {
        callback(std::make_error_code(std::errc::operation_canceled));
      }
    });
}

}

#include "NodeAdapter.moc"
