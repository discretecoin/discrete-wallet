// Copyright (c) 2011-2015 The Cryptonote developers
// Copyright (c) 2016-2022 The Karbowanec developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#pragma once

#include <atomic>
#include <functional>
#include <QElapsedTimer>
#include <QObject>
#include <QThread>
#include <QTimer>

#include <INode.h>
#include <IWalletLegacy.h>
#include "CryptoNoteWrapper.h"
#include "NodeReadWorker.h"
#include "Rpc/RpcServerConfig.h"
#include "System/Dispatcher.h"

namespace CryptoNote {

class Currency;

}

namespace Logging {
  class LoggerManager;
}

namespace WalletGui {

class InProcessNodeInitializer;

class NodeAdapter : public QObject, public INodeCallback {
  Q_OBJECT
  Q_DISABLE_COPY(NodeAdapter)

public:
  static NodeAdapter& instance();

  quintptr getPeerCount();
  CryptoNote::IWalletLegacy* createWallet() const;

  bool init();
  void deinit();
  quint64 getLastKnownBlockHeight() const;
  quint64 getLastLocalBlockHeight() const;
  QDateTime getLastLocalBlockTimestamp() const;
  quint64 getDifficulty();
  quint64 getTxCount();
  quint64 getTxPoolSize();
  quint64 getAltBlocksCount();
  bool isFinalityForkActive();
  quint64 getConnectionsCount();
  quint64 getOutgoingConnectionsCount();
  quint64 getIncomingConnectionsCount();
  quint64 getWhitePeerlistSize();
  quint64 getGreyPeerlistSize();
  quint64 getMinimalFee() const;
  quint64 getCurrentMinimalFee() const;
  uint8_t getCurrentBlockMajorVersion();
  quint64 getAlreadyGeneratedCoins();
  const std::vector<CryptoNote::p2pConnection>& getConnections() const;
  void setInfoVisible(bool _visible);
  qint64 infoStatusAge() const;
  CryptoNote::BlockHeaderInfo getLastLocalBlockHeaderInfo();
  bool startMining(const CryptoPQ::KemPublicKey& viewPub, const CryptoPQ::DsaPublicKey& spendPub, const CryptoPQ::DsaSecretKey& spendSk, size_t threadCount);
  bool stopMining();
  bool isMining();
  quint64 getHashRate();
  NodeType getNodeType() const;
  bool isOffline();

  // Whether the connected node may be asked to resolve an account number. False
  // before init(). See CryptoNoteWrapper.h and Settings.h (NodeSetting::trusted).
  bool isTrustedResolver() const;

  void peerCountUpdated(Node& _node, size_t _count) Q_DECL_OVERRIDE;
  void localBlockchainUpdated(Node& _node, uint64_t _height) Q_DECL_OVERRIDE;
  void lastKnownBlockHeightUpdated(Node& _node, uint64_t _height) Q_DECL_OVERRIDE;
  void connectionStatusUpdated(bool _connected) Q_DECL_OVERRIDE;
  void poolChanged(Node& _node) Q_DECL_OVERRIDE;
  void blockFoundByMiner(Node& _node, uint64_t _reward) Q_DECL_OVERRIDE;

  CryptoNote::INode* getNode();
  System::Dispatcher& getDispatcher();

  void getPqAccount(const std::string& viewPubHex, const std::string& spendPubHex, bool& registered,
                    uint32_t& blockHeight, uint32_t& txIndex, const std::function<void(std::error_code)>& callback);
  void resolvePqAccount(uint32_t blockHeight, uint32_t txIndex, bool& found,
                        std::string& viewPubHex, std::string& spendPubHex, const std::function<void(std::error_code)>& callback);

private:
  Node* m_node;
  QThread m_nodeInitializerThread;
  InProcessNodeInitializer* m_nodeInitializer;
  struct Status {
    CryptoNote::BlockHeaderInfo header{};
    quint64 knownHeight = 0;
    quint64 difficulty = 0;
    quint64 minimumFee = 0;
    quint64 txCount = 0;
    quint64 txPoolSize = 0;
    quint64 altBlocksCount = 0;
    quint64 alreadyGeneratedCoins = 0;
    bool finalityForkActive = false;
    bool initialized = false;
  };

  NodeReadWorker m_statusReader;
  QTimer m_statusTimer;
  Status m_status;
  NodePeerStatus m_peerStatus;
  QElapsedTimer m_infoStatusAge;
  std::atomic<quint64> m_connectionCount{0};
  quint64 m_statusGeneration = 0;
  bool m_statusRunning = false;
  bool m_stopping = false;
  bool m_statusInFlight = false;
  bool m_statusPending = false;
  bool m_peersInFlight = false;
  bool m_peersPending = false;
  bool m_infoVisible = false;

  NodeAdapter();
  ~NodeAdapter();

  void startStatusUpdates();
  void stopStatusUpdates();
  void requestStatusRefresh();
  void requestPeerRefresh();
  void applyStatus(std::optional<Status> _status, quint64 _generation, bool _includesInfo);
  void applyPeerStatus(std::optional<NodePeerStatus> _status, quint64 _generation);
  bool initInProcessNode();
  CryptoNote::CoreConfig makeCoreConfig() const;
  CryptoNote::NetNodeConfig makeNetNodeConfig() const;
  CryptoNote::RpcServerConfig makeRpcServerConfig() const;

Q_SIGNALS:
  void nodeStatusUpdatedSignal();
  void peerStatusUpdatedSignal();
  void localBlockchainUpdatedSignal(quint64 _height);
  void lastKnownBlockHeightUpdatedSignal(quint64 _height);
  void nodeInitCompletedSignal();
  void peerCountUpdatedSignal(quintptr _count);
  void poolChangedSignal();
  void blockFoundByMinerSignal(quint64 _reward);
  void finalityForkStateChangedSignal(bool _active);
  void initNodeSignal(WalletGui::Node** _node, const CryptoNote::Currency* currency, INodeCallback* _callback, Logging::LoggerManager* _loggerManager,
    const CryptoNote::CoreConfig& _coreConfig, const CryptoNote::NetNodeConfig& _netNodeConfig, const CryptoNote::RpcServerConfig& _rpcServerConfig);
  void deinitNodeSignal(WalletGui::Node** _node);
  void connectionFailedSignal();
  void connectionStatusUpdatedSignal(bool _connected);
};

}
