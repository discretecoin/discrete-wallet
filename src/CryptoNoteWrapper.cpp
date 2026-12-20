// Copyright (c) 2011-2015 The Cryptonote developers
// Copyright (c) 2016-2026 The Karbowanec developers
// Copyright (c) 2026 The Discrete developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <atomic>
#include <limits>
#include <future>
#include "CryptoNoteWrapper.h"
#include "Checkpoints/Checkpoints.h"
#include "Checkpoints/CheckpointsData.h"
#include "CheckpointsDns/CheckpointsDnsFetch.h"
#include "Common/StringTools.h"
#include "CryptoNoteCore/CryptoNoteBasicImpl.h"
#include "CryptoNoteCore/CryptoNoteFormatUtils.h"
#include "CryptoNoteCore/CryptoNoteTools.h"
#include "CryptoNoteCore/Currency.h"
#include "NodeRpcProxy/NodeRpcProxy.h"
#include "CryptoNoteCore/CoreConfig.h"
#include "P2p/NetNodeConfig.h"
#include "CryptoNoteCore/Core.h"
#include "CryptoNoteCore/Miner.h"
#include "CryptoNoteCore/MinerConfig.h"
#include "CryptoNoteCore/TransactionExtra.h"
#include "Rpc/CoreRpcServerCommandsDefinitions.h"
#include "Rpc/RpcServer.h"
#include "Rpc/JsonRpc.h"
#include "CryptoNoteProtocol/CryptoNoteProtocolHandler.h"
#include "InProcessNode/InProcessNode.h"
#include "P2p/NetNode.h"
#include "WalletLegacy/WalletLegacy.h"
#include "Logging/LoggerManager.h"
#include "LoggerAdapter.h"
#include "CurrencyAdapter.h"
#include "Settings.h"

#ifndef AUTO_VAL_INIT
#define AUTO_VAL_INIT(n) boost::value_initialized<decltype(n)>()
#endif

namespace WalletGui {

namespace {

inline std::string interpret_rpc_response(bool ok, const std::string& status) {
  std::string err;
  if (ok) {
    if (status == CORE_RPC_STATUS_BUSY) {
      err = "daemon is busy. Please try later";
    } else if (status != CORE_RPC_STATUS_OK) {
      err = status;
    }
  } else {
    err = "possible lost connection to daemon";
  }
  return err;
}

}

Node::~Node() {
}

class RpcNode : public CryptoNote::INodeObserver, public CryptoNote::INodeRpcProxyObserver, public Node {
public:
  Logging::LoggerManager& m_logManager;
  RpcNode(const CryptoNote::Currency& currency, INodeCallback& callback, Logging::LoggerManager& logManager,
          const std::string& nodeHost, unsigned short nodePort, bool &enableSSL, bool trusted) :
    m_callback(callback),
    m_currency(currency),
    m_dispatcher(),
    m_logManager(logManager),
    m_logger(m_logManager, "RpcNode"),
    m_node(nodeHost, nodePort, "/", enableSSL)
  {
    m_node.addObserver(dynamic_cast<INodeObserver*>(this));
    m_node.addObserver(dynamic_cast<INodeRpcProxyObserver*>(this));
    // Only ever set, never cleared: this is the user's own decision, and the
    // proxy keeps it separate from the trust it derives from the endpoint, so
    // leaving it alone for an untrusted node still allows loopback and the
    // project's own endpoints to qualify on their own terms.
    if (trusted) {
      m_node.setTrustedResolver(true);
    }
  }

  ~RpcNode() override {
  }

  void init(const std::function<void(std::error_code)>& callback) override {
    m_logger(Logging::DEBUGGING) << "Initializing RpcNode...";
    m_node.init(callback);
  }

  void deinit() override {
  }

  uint64_t getLastKnownBlockHeight() const override {
    return m_node.getLastKnownBlockHeight();
  }

  uint64_t getLastLocalBlockHeight() const override {
    return m_node.getLastLocalBlockHeight();
  }

  uint64_t getLastLocalBlockTimestamp() const override {
    return m_node.getLastLocalBlockTimestamp();
  }

  uint64_t getPeerCount() override {
    return m_node.getPeerCount();
  }

  uint64_t getMinimalFee() override {
    return m_node.getMinimalFee();
  }

  uint64_t getDifficulty() override {
    return m_node.getNextDifficulty();
  }

  uint64_t getTxCount() override {
    return m_node.getTransactionsCount();
  }

  uint64_t getTxPoolSize() override {
    return m_node.getTransactionsPoolSize();
  }

  uint64_t getAltBlocksCount() override {
    return m_node.getAltBlocksCount();
  }

  bool isFinalityForkActive() override {
    return m_node.getFinalityForkActive();
  }

  uint64_t getConnectionsCount() override {
    return m_node.getOutConnectionsCount();
  }

  uint64_t getOutgoingConnectionsCount() override {
    return m_node.getOutConnectionsCount();
  }

  uint64_t getIncomingConnectionsCount() override {
    return m_node.getIncConnectionsCount();
  }

  uint64_t getWhitePeerlistSize() override {
    return m_node.getWhitePeerlistSize();
  }

  uint64_t getGreyPeerlistSize() override {
    return m_node.getGreyPeerlistSize();
  }

  CryptoNote::BlockHeaderInfo getLastLocalBlockHeaderInfo() override {
    return m_node.getLastLocalBlockHeaderInfo();
  }

  uint8_t getCurrentBlockMajorVersion() override {
    return getLastLocalBlockHeaderInfo().majorVersion;
  }

  uint64_t getNextReward() override {
    return m_node.getNextReward();
  }

  // Built-in mining needs in-process access to the wallet's spend secret to
  // sign each candidate block (identity-bound mining). A remote RPC node has
  // no such access, so mining is unsupported there.
  bool startMining(const CryptoPQ::KemPublicKey&, const CryptoPQ::DsaPublicKey&,
                   const CryptoPQ::DsaSecretKey&, size_t) override {
    return false;
  }

  bool stopMining() override {
    return false;
  }

  bool isMining() override {
    return false;
  }

  uint64_t getHashRate() override {
    return 0;
  }

  uint64_t getAlreadyGeneratedCoins() override {
    return m_node.getAlreadyGeneratedCoins();
  }

  void requestPeerStatus(bool includeDetails, PeerStatusCallback callback) override {
    NodePeerStatus status;
    status.peerCount = getPeerCount();
    status.connectionsCount = getConnectionsCount();
    if (!includeDetails) {
      callback(std::move(status));
      return;
    }
    status.outgoingConnectionsCount = getOutgoingConnectionsCount();
    status.incomingConnectionsCount = getIncomingConnectionsCount();
    status.whitePeerlistSize = getWhitePeerlistSize();
    status.greyPeerlistSize = getGreyPeerlistSize();
    auto response = std::make_shared<NodePeerStatus>(std::move(status));
    m_node.getConnections(response->connections, [response, callback = std::move(callback)](std::error_code ec) {
      if (ec) {
        response->connections.clear();
      }
      callback(std::move(*response));
    });
  }

  bool isTrustedResolver() const override {
    return m_node.isTrustedResolver();
  }

  NodeType getNodeType() const override {
    return NodeType::RPC;
  }

  CryptoNote::IWalletLegacy* createWallet() override {
    auto* wallet = new CryptoNote::WalletLegacy(m_currency, m_node, m_logManager);
    wallet->setPqLegacyScanWindow(
        Settings::instance().getPqLegacyScanWindow());
    return wallet;
  }

  System::Dispatcher& getDispatcher() override {
     return m_dispatcher;
  }

  CryptoNote::INode* getNode() override {
    return &m_node;
  }

  void getPqAccount(const std::string& viewPubHex, const std::string& spendPubHex, bool& registered,
                    uint32_t& blockHeight, uint32_t& txIndex, const std::function<void(std::error_code)>& callback) override {
    m_node.getPqAccount(viewPubHex, spendPubHex, registered, blockHeight, txIndex, callback);
  }

  void resolvePqAccount(uint32_t blockHeight, uint32_t txIndex, bool& found,
                        std::string& viewPubHex, std::string& spendPubHex, const std::function<void(std::error_code)>& callback) override {
    m_node.resolvePqAccount(blockHeight, txIndex, found, viewPubHex, spendPubHex, callback);
  }

private:
  INodeCallback& m_callback;
  const CryptoNote::Currency& m_currency;
  CryptoNote::NodeRpcProxy m_node;
  System::Dispatcher m_dispatcher;
  Logging::LoggerRef m_logger;

  void peerCountUpdated(size_t count) override {
    m_callback.peerCountUpdated(*this, count);
  }

  void localBlockchainUpdated(uint32_t height) override {
    m_callback.localBlockchainUpdated(*this, height);
  }

  void lastKnownBlockHeightUpdated(uint32_t height) override {
    m_callback.lastKnownBlockHeightUpdated(*this, height);
  }

  void poolChanged() override {
    m_callback.poolChanged(*this);
  }

  // INodeRpcProxyObserver
  void connectionStatusUpdated(bool _connected) override {
    m_callback.connectionStatusUpdated(_connected);
  }
};

class InprocessNode : public CryptoNote::INodeObserver, public Node {
public:
  Logging::LoggerManager& m_logManager;
  InprocessNode(const CryptoNote::Currency& currency, Logging::LoggerManager& logManager, const CryptoNote::CoreConfig& coreConfig,
    const CryptoNote::NetNodeConfig& netNodeConfig, const CryptoNote::RpcServerConfig& rpcServerConfig, INodeCallback& callback) :
    m_currency(currency), m_dispatcher(),
    m_callback(callback),
    m_logManager(logManager),
    m_logger(m_logManager, "InprocessNode"),
    m_coreConfig(coreConfig),
    m_netNodeConfig(netNodeConfig),
    m_rpcServerConfig(rpcServerConfig),
    m_rpcServer(nullptr),
    m_protocolHandler(currency, m_dispatcher, m_core, nullptr, logManager),
    m_core(currency, &m_protocolHandler, logManager, m_dispatcher),
    m_nodeServer(m_dispatcher, m_protocolHandler, logManager),
    m_node(m_core, m_protocolHandler)
  {

      // First-seen finality is a network-wide consensus rule enforced from genesis
      // by CRYPTONOTE_FINALITY_DEPTH — not a runtime option (see the core's
      // CryptoNoteConfig.h). Nothing to configure here; we only build and install
      // the checkpoint set.
      if (Settings::instance().withoutCheckpoints()) {
        m_logger(Logging::INFO) << "Loading without checkpoints";
      } else if (Settings::instance().isTestnet()) {
        m_logger(Logging::INFO) << "Running in Testnet mode";
      } else {
        CryptoNote::Checkpoints checkpoints(logManager);
        // Hardcoded checkpoints first, then DNS — same order the daemon uses.
        // fetchDnsCheckpoints compares each verified DNS checkpoint against what
        // is already loaded so it can report a conflict; seeding the built-in set
        // beforehand is what gives that check anything to compare against (and
        // avoids add_checkpoint rejecting a duplicate height afterwards).
        for (const CryptoNote::CheckpointData& checkpoint : CryptoNote::CHECKPOINTS) {
          checkpoints.add_checkpoint(checkpoint.height, checkpoint.blockId);
        }
        // Bounded internally by a wall-clock deadline, so an unreachable or
        // silent DNS/web server delays GUI startup by seconds, not forever.
        CryptoNote::fetchDnsCheckpoints(checkpoints, logManager,
                                        m_currency.genesisBlockHash(),
                                        /*testnet=*/false);
        m_core.set_checkpoints(std::move(checkpoints));
      }

      m_core.set_cryptonote_protocol(&m_protocolHandler);
      m_protocolHandler.set_p2p_endpoint(&m_nodeServer);
  }

  ~InprocessNode() override {
    m_peerStatusActive->store(false);
  }

  void init(const std::function<void(std::error_code)>& callback) override {

    m_logger(Logging::INFO) << "Initializing InprocessNode...";

    try {
      if (!m_core.init(m_coreConfig, CryptoNote::MinerConfig(), true)) {
        callback(make_error_code(CryptoNote::error::NOT_INITIALIZED));
        return;
      }

      if(Settings::instance().getRollBack() != std::numeric_limits<uint32_t>::max()) {
        m_core.rollbackBlockchain(Settings::instance().getRollBack());
      }

      if (!m_nodeServer.init(m_netNodeConfig)) {
        callback(make_error_code(CryptoNote::error::NOT_INITIALIZED));
        return;
      }

      if (Settings::instance().hasRunRpc()) {
        m_logger(Logging::INFO) << "Starting core rpc server...";
        m_rpcServer = new CryptoNote::RpcServer(m_rpcServerConfig, m_dispatcher, m_logManager, m_core, m_nodeServer, m_protocolHandler);
        m_rpcServer->start();
        m_logger(Logging::INFO) << "Core rpc server started ok";
      }

    } catch (std::runtime_error& _err) {
      callback(make_error_code(CryptoNote::error::NOT_INITIALIZED));
      return;
    }

    m_node.init([this, callback](std::error_code ec) {
      m_node.addObserver(dynamic_cast<INodeObserver*>(this));
      callback(ec);
    });

    m_nodeServer.run();
    m_nodeServer.deinit();
    if (Settings::instance().hasRunRpc() && m_rpcServer != nullptr) {
      m_rpcServer->stop();
    }
    m_core.deinit();
    m_node.shutdown();
  }

  void deinit() override {
    m_peerStatusActive->store(false);
    m_nodeServer.sendStopSignal();
  }

  uint64_t getLastKnownBlockHeight() const override {
    return m_node.getLastKnownBlockHeight();
  }

  uint64_t getLastLocalBlockHeight() const override {
    return m_node.getLastLocalBlockHeight();
  }

  uint64_t getLastLocalBlockTimestamp() const override {
    return m_node.getLastLocalBlockTimestamp();
  }

  uint64_t getPeerCount() override {
    return m_nodeServer.get_connections_count();
  }

  uint64_t getDifficulty() override {
    return m_core.getNextBlockDifficulty();
  }

  uint64_t getTxCount() override {
    return m_core.getBlockchainTotalTransactions() - m_core.getCurrentBlockchainHeight();
  }

  uint64_t getTxPoolSize() override {
    return m_core.getPoolTransactionsCount();
  }

  uint64_t getAltBlocksCount() override {
    return m_core.getAlternativeBlocksCount();
  }

  bool isFinalityForkActive() override {
    return m_core.getFinalityForkState().active;
  }

  uint64_t getConnectionsCount() override {
    return m_nodeServer.get_connections_count();
  }

  uint64_t getOutgoingConnectionsCount() override {
    return m_nodeServer.get_outgoing_connections_count();
  }

  uint64_t getIncomingConnectionsCount() override {
    return m_nodeServer.get_connections_count() - m_nodeServer.get_outgoing_connections_count();
  }

  uint64_t getWhitePeerlistSize() override {
    return m_nodeServer.getPeerlistManager().get_white_peers_count();
  }

  uint64_t getGreyPeerlistSize() override {
    return m_nodeServer.getPeerlistManager().get_gray_peers_count();
  }

  uint64_t getMinimalFee() override {
    return m_core.getMinimalFee();
  }

  CryptoNote::BlockHeaderInfo getLastLocalBlockHeaderInfo() override {
    return m_node.getLastLocalBlockHeaderInfo();
  }

  uint8_t getCurrentBlockMajorVersion() override {
    return getLastLocalBlockHeaderInfo().majorVersion;
  }

  uint64_t getNextReward() override {
    return m_node.getNextReward();
  }

  // In-process mining: the wallet's already-derived PQ identity is handed
  // straight to Core's own built-in PQ miner (the same miner the daemon's
  // start_mining/stop_mining RPC drives), which threads the nonce search and
  // signs each candidate block with spendSk itself. See CryptoNoteCore/Miner.cpp.
  bool startMining(const CryptoPQ::KemPublicKey& viewPub, const CryptoPQ::DsaPublicKey& spendPub,
                   const CryptoPQ::DsaSecretKey& spendSk, size_t threadCount) override {
    return m_core.get_miner().startPq(viewPub, spendPub, spendSk, threadCount);
  }

  bool stopMining() override {
    return m_core.get_miner().stop();
  }

  bool isMining() override {
    return m_core.get_miner().is_mining();
  }

  uint64_t getHashRate() override {
    return m_core.get_miner().get_speed();
  }

  uint64_t getAlreadyGeneratedCoins() override {
    return m_node.getAlreadyGeneratedCoins();
  }

  void requestPeerStatus(bool includeDetails, PeerStatusCallback callback) override {
    // The P2P connection table and peer lists belong to the server dispatcher.
    // The dispatcher can drain queued contexts after the server is destroyed.
    m_dispatcher.remoteSpawn([this, active = m_peerStatusActive, includeDetails,
                              callback = std::move(callback)] {
      if (!active->load()) {
        return;
      }
      try {
        NodePeerStatus status;
        status.connectionsCount = getConnectionsCount();
        status.peerCount = status.connectionsCount;
        if (includeDetails) {
          status.outgoingConnectionsCount = getOutgoingConnectionsCount();
          status.incomingConnectionsCount = status.connectionsCount - status.outgoingConnectionsCount;
          status.whitePeerlistSize = getWhitePeerlistSize();
          status.greyPeerlistSize = getGreyPeerlistSize();
          std::vector<CryptoNote::CryptoNoteConnectionContext> peers;
          if (!m_protocolHandler.getConnections(peers)) {
            callback(std::nullopt);
            return;
          }
          status.connections.reserve(peers.size());
          for (const auto& peer : peers) {
            CryptoNote::p2pConnection entry;
            entry.version = peer.version;
            entry.connection_state = static_cast<CryptoNote::p2pConnection::state>(peer.m_state);
            entry.connection_id = peer.m_connection_id;
            entry.remote_ip = peer.m_remote_ip;
            entry.remote_port = peer.m_remote_port;
            entry.is_incoming = peer.m_is_income;
            entry.started = static_cast<uint64_t>(peer.m_started);
            entry.remote_blockchain_height = peer.m_remote_blockchain_height;
            entry.last_response_height = peer.m_last_response_height;
            status.connections.push_back(entry);
          }
        }
        callback(std::move(status));
      } catch (const std::exception&) {
        callback(std::nullopt);
      }
    });
  }

  // The built-in node is this process. Its answers come from the chain this
  // wallet itself validated, so there is no third party to trust.
  bool isTrustedResolver() const override {
    return true;
  }

  NodeType getNodeType() const override {
    return NodeType::IN_PROCESS;
  }

  CryptoNote::IWalletLegacy* createWallet() override {
    auto* wallet = new CryptoNote::WalletLegacy(m_currency, m_node, m_logManager);
    wallet->setPqLegacyScanWindow(
        Settings::instance().getPqLegacyScanWindow());
    return wallet;
  }

  System::Dispatcher& getDispatcher() override {
     return m_dispatcher;
  }

  CryptoNote::INode* getNode() override {
    return &m_node;
  }

  // CryptoNote::InProcessNode does not implement the PQ account registry (it is
  // declared concrete-only on Core, not on the abstract ICore it wraps), so we
  // reach the registry directly through the Core instance this class already
  // owns — mirroring exactly what RpcServer::on_get_pq_account /
  // on_resolve_pq_account do for the RPC path.
  void getPqAccount(const std::string& viewPubHex, const std::string& spendPubHex, bool& registered,
                    uint32_t& blockHeight, uint32_t& txIndex, const std::function<void(std::error_code)>& callback) override {
    std::array<uint8_t, TX_EXTRA_PQ_VIEW_PUBKEY_SIZE> viewPub;
    std::array<uint8_t, TX_EXTRA_PQ_SPEND_PUBKEY_SIZE> spendPub;
    size_t sz = 0;
    if (!Common::fromHex(viewPubHex, viewPub.data(), viewPub.size(), sz) || sz != viewPub.size() ||
        !Common::fromHex(spendPubHex, spendPub.data(), spendPub.size(), sz) || sz != spendPub.size()) {
      callback(make_error_code(CryptoNote::error::WalletErrorCodes::INTERNAL_WALLET_ERROR));
      return;
    }

    registered = m_core.getPqAccountNumber(CryptoNote::getPqAccountIdentityHash(viewPub, spendPub), blockHeight, txIndex);
    if (!registered) {
      blockHeight = 0;
      txIndex = 0;
    }
    callback(std::error_code());
  }

  void resolvePqAccount(uint32_t blockHeight, uint32_t txIndex, bool& found,
                        std::string& viewPubHex, std::string& spendPubHex, const std::function<void(std::error_code)>& callback) override {
    std::array<uint8_t, TX_EXTRA_PQ_VIEW_PUBKEY_SIZE> viewPub;
    std::array<uint8_t, TX_EXTRA_PQ_SPEND_PUBKEY_SIZE> spendPub;
    found = m_core.resolvePqAccountNumber(blockHeight, txIndex, viewPub, spendPub);
    if (found) {
      viewPubHex = Common::toHex(viewPub.data(), viewPub.size());
      spendPubHex = Common::toHex(spendPub.data(), spendPub.size());
    }
    callback(std::error_code());
  }

private:
  INodeCallback& m_callback;
  const CryptoNote::Currency& m_currency;
  System::Dispatcher m_dispatcher;
  CryptoNote::CoreConfig m_coreConfig;
  CryptoNote::NetNodeConfig m_netNodeConfig;
  CryptoNote::RpcServerConfig m_rpcServerConfig;
  CryptoNote::Core m_core;
  CryptoNote::CryptoNoteProtocolHandler m_protocolHandler;
  CryptoNote::NodeServer m_nodeServer;
  CryptoNote::InProcessNode m_node;
  std::shared_ptr<std::atomic_bool> m_peerStatusActive = std::make_shared<std::atomic_bool>(true);
  std::future<bool> m_nodeServerFuture;
  Logging::LoggerRef m_logger;
  CryptoNote::RpcServer* m_rpcServer;

  void peerCountUpdated(size_t count) override {
    m_callback.peerCountUpdated(*this, count);
  }

  void localBlockchainUpdated(uint32_t height) override {
    m_callback.localBlockchainUpdated(*this, height);
  }

  void lastKnownBlockHeightUpdated(uint32_t height) override {
    m_callback.lastKnownBlockHeightUpdated(*this, height);
  }

  void poolChanged() override {
    m_callback.poolChanged(*this);
  }

  void blockFoundByMiner(uint64_t reward) override {
    m_callback.blockFoundByMiner(*this, reward);
  }

  // dummy, used only for INodeRpcProxyObserver
  void connectionStatusUpdated(bool _connected) {
    m_callback.connectionStatusUpdated(_connected);
  }
};

Node* createRpcNode(const CryptoNote::Currency& currency, INodeCallback& callback, Logging::LoggerManager& logManager,  const std::string& nodeHost, unsigned short nodePort, bool enableSSL, bool trusted) {
  return new RpcNode(currency, callback, logManager, nodeHost, nodePort, enableSSL, trusted);
}

Node* createInprocessNode(const CryptoNote::Currency& currency, Logging::LoggerManager& logManager,
  const CryptoNote::CoreConfig& coreConfig, const CryptoNote::NetNodeConfig& netNodeConfig, const CryptoNote::RpcServerConfig& rpcServerConfig, INodeCallback& callback) {
  return new InprocessNode(currency, logManager, coreConfig, netNodeConfig, rpcServerConfig, callback);
}

}
