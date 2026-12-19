#pragma once
#include <PluginInterface.h>
#include <PacketLogger.h>
#include <RakNetStatistics.h>
#include <BitStream.h>
#include "Streaming.h"
#include "Network/Players.h"
#include "v8world/Assembly.h"
#include "v8world/Mechanism.h"
#include "util/Profiling.h"
#include "util/Events.h"
#include <boost/scoped_ptr.hpp>

class RakPeer;
class RakPeerInterface;

class PacketLogger;

namespace RBX
{
	namespace Stats
	{
		class Item;
		class StatsService;
	}

	namespace Network
	{
		extern const char* const sMarker;

		class Marker : public DescribedNonCreatable<Marker, Reflection::DescribedBase, &sMarker>, private boost::noncopyable
		{
		private:
			bool returned;
		public:
			static Reflection::SignalDesc<Marker, void(void)> event_Returned;
			static Reflection::SignalDesc<Marker, void(float)> event_Progress;

		private:
			Marker()
				: returned(false)
			{
			}
		public:

#pragma warning (push)
#pragma warning (disable : 4311) // warning C4311: 'reinterpret_cast' : pointer truncation from 'const RBX::Network::Marker *const ' to 'long'

			long id() const
			{
				return reinterpret_cast<long>(this);
			}

#pragma warning (pop)

			void fireReturned();

		public:
			static boost::shared_ptr<Marker> newMarker()
			{
				return boost::shared_ptr<Marker>(new Marker);
			}
			static Marker* fromId(long);
		};

		extern const char* const sReplicator;

		class Replicator : public DescribedNonCreatable<Replicator, IdSerializer, &sReplicator>, public PluginInterface
		{
			class __declspec(novtable) Item : private boost::noncopyable
			{
			public:
				enum ItemType
				{
					ItemTypeEnd,
					ItemTypeDelete,
					ItemTypeNew,
					ItemTypeChangeProperty,
					ItemTypeMarker
				};

			protected:
				Replicator& replicator;

			protected:
				Item(Replicator& replicator)
					: replicator(replicator)
				{
				}
			public:
				virtual ~Item()
				{
				}
				virtual void write(RakNet::BitStream& bitStream) = 0;
				
			public:
				static void writeItemType(RakNet::BitStream& stream, ItemType value);
				static void readItemType(RakNet::BitStream& stream, ItemType& value);
			};

			class ItemSender : private boost::noncopyable
			{
			private:
				Replicator& replicator;
				RakPeerInterface* peer;
				RakNet::BitStream bitStream;
				const int maxStreamSize;
			public:
				bool sentItems;

			private:
				void openPacket();
				void closePacket();
			public:
				ItemSender(Replicator& replicator, RakPeerInterface* peer);
				~ItemSender();
				bool send(Item& item);
			};

			class JobSender : public boost::noncopyable
			{
			private:
				const Assembly* firstA;
				const Mechanism* firstM;
				Replicator& replicator;
				RakPeerInterface* peer;
				bool hasOpenPacket;
				RakNet::BitStream bitStream;
				PacketPriority packetPriority;
			public:
				bool sentPacket;
			private:
				static const size_t maxStreamSize;

			private:
				void openPacket();
				void closePacket();
			public:
				JobSender(Replicator& replicator, RakPeerInterface* peer);
				void close();
				~JobSender();
				void setPacketPriority(PacketPriority packetPriority);
				bool report(const Mechanism& m);
				bool operator()(Mechanism&);
			};

			class MarkerItem : public Item
			{
			private:
				int id;

			public:
				MarkerItem(Replicator& replicator, int id)
					: Item(replicator),
					  id(id)
				{
				}
				virtual void write(RakNet::BitStream& bitStream);
			};

			class NewInstanceItem : public Item
			{
			private:
				boost::shared_ptr<Instance> instance;

			public:
				NewInstanceItem(Replicator& replicator, const boost::shared_ptr<Instance>& instance);
				virtual void write(RakNet::BitStream&);
			};

			class ReplicatorStatsItem : public Stats::Item
			{
			private:
				Stats::Item* waitingRefs;
				Stats::Item* packetLoss;
				Stats::Item* ping;
				Stats::Item* instanceSize;
				Stats::Item* bps;
				const boost::shared_ptr<Replicator> replicator;
				const RakNetStatistics* statistics;
			public:
				unsigned instanceCount;
				unsigned instanceBits;

			public:
				ReplicatorStatsItem(const boost::shared_ptr<Replicator>& replicator, const RakNetStatistics* statistics);
				virtual void update();
			};

			class ChangePropertyItem : public Item
			{
			private:
				const Reflection::PropertyDescriptor& desc;
				const boost::shared_ptr<const Instance> instance;

			public:
				ChangePropertyItem(Replicator& replicator, const boost::shared_ptr<const Instance>& instance, const Reflection::PropertyDescriptor& desc);
				virtual void write(RakNet::BitStream& bitStream);
			};

			class DeleteInstanceItem : public Item
			{
			private:
				boost::shared_ptr<const Instance> instance;

			public:
				DeleteInstanceItem(Replicator& replicator, const boost::shared_ptr<const Instance>& instance);
				virtual void write(RakNet::BitStream& bitStream);
			};

		private:
			G3D::RealTime lastSendTime;
			MechanismTracker jobStagePos;
			G3D::RealTime lastCharacterSendTime;
			boost::shared_ptr<ReplicatorStatsItem> statsItem;
			std::map<const Reflection::PropertyDescriptor*, boost::shared_ptr<SharedStringDictionary>> strings;
			SharedStringDictionary classNames;
			SharedStringDictionary propNames;
		protected:
			std::vector<Instance*> replicationContainers;
			std::vector<boost::signals::connection> replicationContainerConnections;
			Players* players;
			std::list<boost::shared_ptr<Item>> pendingItems;
			std::set<const Instance*> pendingNewInstances;
			std::set<const Instance*> pendingDeleteInstances;
			bool sendPhysicsEnabled;
			const Reflection::Property* deserializeProperty;
			Instance* removingInstance;
			std::set<boost::weak_ptr<Instance>> deleteOnDisconnectInstances;
			std::map<boost::shared_ptr<Instance>, boost::signals::connection> propertyChangedConnections;
			std::queue<boost::shared_ptr<Marker>> incomingMarkers;
			std::map<const Name*, boost::shared_ptr<Instance>> defaultObjects;
			boost::scoped_ptr<Profiling::CodeProfiler> profileReplication;
			boost::scoped_ptr<Profiling::CodeProfiler> profileDataListening;
			boost::scoped_ptr<Profiling::CodeProfiler> profileDataIn;
			boost::scoped_ptr<Profiling::CodeProfiler> profileDataOut;
			boost::scoped_ptr<Profiling::CodeProfiler> profilePhysicsIn;
			boost::scoped_ptr<Profiling::CodeProfiler> profilePhysicsOut;
		private:
			bool receivedGlobals;
		public:
			bool disconnected;
			RakPeerInterface* peer;
			const SystemAddress remotePlayerId;

		public:
			static Reflection::BoundProp<int, 1> prop_maxDataModelSendBuffer;
			static Reflection::SignalDesc<Replicator, void(std::string, bool)> event_Disconnection;

		protected:
			virtual Player* findTargetPlayer();
			Mechanism* findTargetPlayerCharacterMechanism();
		public:
			Replicator(SystemAddress remotePlayerId, RakPeerInterface* peer);
			virtual ~Replicator();
			boost::shared_ptr<Instance> getPlayer()
			{
				return shared_from(findTargetPlayer());
			}
			virtual void Update(RakPeerInterface* peer);
			virtual PluginReceiveResult OnReceive(RakPeerInterface* peer, Packet* packet);
			virtual const Name& getClassName() const
			{
				return Name::getNullName();
			}
			virtual XmlElement* write()
			{
				return NULL;
			}
			boost::shared_ptr<Reflection::DescribedBase> sendMarker();
			bool isSerializePending(const Instance* instance) const;
			bool isPropertyChangedPending(const Reflection::Property&) const;
			void requestCharacter();
			void closeConnection();
		protected:
			virtual void onServiceProvider(const ServiceProvider* oldProvider, const ServiceProvider* newProvider);
			void onDescendentAdded(boost::shared_ptr<Instance> descendent);
			void onDescendentRemoving(boost::shared_ptr<Instance> descendent);
			void onPropertyChanged(boost::shared_ptr<Instance> instance, const Reflection::PropertyDescriptor* descriptor);
			const Instance* getDefault(const Name& className);
			void deleteDisconnectInstances();
			void connectPropertyChanged(boost::shared_ptr<Instance> instance);
			void disconnectPropertyChanged(boost::shared_ptr<Instance> instance);
			virtual bool wantReplicate(const Instance* source) const;
			virtual void onSentMarker(long id)
			{
				return;
			}
		private:
			void disconnectAllPropertyChangedConnections();
			void connectToReplicationContainers();
			void removeFromPendingProperties(const Instance*);
			bool removeFromPendingNewInstances(const Instance* instance);
			bool removeFromPendingDeleteInstances(const Instance* instance);
			bool isChildOfPendingDeleteInstance(const Instance* instance) const;
			bool isInReplicationScope(const Instance* instance) const;
			bool sendItems();
			bool sendPhysicsPacket();
			void sendPhysicsData(RakNet::BitStream& bitStream, const Mechanism& mechanism);
			void sendPhysicsData(RakNet::BitStream&, const Assembly&);
			void createStatsItems(Stats::StatsService* stats);
			virtual bool remoteDeleteOnDisconnect(const Instance* instance) const;
			void serializeValue(const Reflection::ConstProperty& property, bool includeLength, RakNet::BitStream& outBitStream);
			void deserializeValue(RakNet::BitStream& inBitStream, bool lengthIncluded, Reflection::Property& property);
			void skipValue(RakNet::BitStream&);
			void receiveData(Packet* packet);
			void readInstanceNew(RakNet::BitStream&);
			void readInstanceDelete(RakNet::BitStream& inBitstream);
			void readChangedProperty(RakNet::BitStream&);
			void readMarker(RakNet::BitStream& inBitstream);
			bool getCameFromRemotePlayer(const Instance*) const;
			void setCameFromRemotePlayer(Instance*);
			SharedStringDictionary& getSharedDictionary(const Reflection::PropertyDescriptor& descriptor);
			PluginReceiveResult OnReceive_ID_TIMESTAMP(Packet*);
			virtual bool canSendItems();
		};

		extern const char* const sPeer;

		class Peer : public Reflection::Described<Peer, &sPeer, Instance>, public PluginInterface, public Listener<RunService, Heartbeat>
		{
		private:
			boost::scoped_ptr<PacketLogger> logger;
			boost::scoped_ptr<Profiling::ThreadProfiler> profilePacketsThread;
		protected:
			const boost::scoped_ptr<RakPeer> rakPeer;

		protected:
			Peer();
			virtual ~Peer();
			virtual bool askAddChild(const Instance* instance) const
			{
				return dynamic_cast<const Replicator*>(instance) != NULL;
			}
			RakPeerInterface* peerInterface();
			void updateLogger();
			void updateNetworkSimulator();
			virtual void onEvent(const RunService* source, Heartbeat event);
			virtual void Update(RakPeerInterface* peer);
			virtual void onServiceProvider(const ServiceProvider* oldProvider, const ServiceProvider* newProvider);
		};
	}
}

class FilePacketLogger : public PacketLogger
{
private:
	FILE* packetLogFile;
	
public:
	FilePacketLogger(RBX::Network::Peer*);
	virtual ~FilePacketLogger();
	virtual void OnAttach(RakPeerInterface* peer);
	virtual void WriteLog(const char*);
};
