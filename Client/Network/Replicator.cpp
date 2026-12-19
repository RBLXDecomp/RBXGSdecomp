#include <RakPeer.h>
#include <PacketLogger.h>
#include <GetTime.h>
#include "Replicator.h"
#include "NetworkSettings.h"
#include "PacketIds.h"
#include "security/SecurityContext.h"
#include "v8datamodel/Lighting.h"
#include "v8datamodel/Stats.h"
#include "v8datamodel/PartInstance.h"
#include "v8datamodel/Hopper.h"
#include "v8datamodel/Teams.h"
#include "v8datamodel/JointsService.h"
#include "v8world/SimJobStage.h"
#include "util/Log.h"
#include "util/standardout.h"
#include "util/ScopedAssign.h"
#include <g3d/system.h>
#include "IdManager.h"

static RBX::Reflection::BoundFuncDesc<RBX::Network::Replicator, boost::shared_ptr<RBX::Reflection::DescribedBase>(void), 0> func_SendMarker(&RBX::Network::Replicator::sendMarker, "SendMarker", RBX::Reflection::FunctionDescriptor::NeedTrustedCaller);
static RBX::Reflection::BoundFuncDesc<RBX::Network::Replicator, void(void), 0> func_requestCharacter(&RBX::Network::Replicator::requestCharacter, "RequestCharacter", RBX::Reflection::FunctionDescriptor::NeedTrustedCaller);
static RBX::Reflection::BoundFuncDesc<RBX::Network::Replicator, void(void), 0> func_closeConnection(&RBX::Network::Replicator::closeConnection, "CloseConnection", RBX::Reflection::FunctionDescriptor::NeedTrustedCaller);

static RBX::Reflection::BoundFuncDesc<RBX::Network::Replicator, boost::shared_ptr<RBX::Instance>(void), 0> prop_RemotePlayer(&RBX::Network::Replicator::getPlayer, "GetPlayer", RBX::Reflection::FunctionDescriptor::NeedTrustedCaller);

RBX::Reflection::BoundProp<int, 1> RBX::Network::Replicator::prop_maxDataModelSendBuffer("MaxDataModelSendBuffer", "Replication", &RBX::NetworkSettings::maxDataModelSendBuffer, RBX::Reflection::PropertyDescriptor::STANDARD);

RBX::Reflection::SignalDesc<RBX::Network::Marker, void(void)> RBX::Network::Marker::event_Returned("Received");
RBX::Reflection::SignalDesc<RBX::Network::Replicator, void(std::string, bool)> RBX::Network::Replicator::event_Disconnection("Disconnection", "peer", "lostConnection");

enum ValueType // NOTE: may not be intended for this file
{
	ValueType_nil,
	ValueType_string,
	ValueType_bool,
	ValueType_int,
	ValueType_float,
	ValueType_BrickColor,
	ValueType_Color3,
	ValueType_Vector3,
	ValueType_BrickVector,
	ValueType_CoordinateFrame,
	ValueType_Enum,
	ValueType_Ref,
	ValueType_ContentId
};

class ExtractorHack : public RakPeer
{
public:
	HANDLE getProcessPacketsThreadHandle() // the lengths you have to go through to get a protected member
	{
		return processPacketsThreadHandle;
	}
};

static void checkDisconnect(RBX::Instance* instance)
{
	RBX::Network::Replicator* repl = dynamic_cast<RBX::Network::Replicator*>(instance);

	if (repl && repl->disconnected)
	{
		repl->setParent(NULL);
	}
}

void writeValueType(bool includeLength, ValueType vt, RakNet::BitStream& outBitStream)
{
	if (includeLength)
	{
		unsigned char c = (unsigned char)vt;
		outBitStream.WriteBits(&c, 4, true);
	}
}

FilePacketLogger::FilePacketLogger(RBX::Network::Peer* peer)
	: packetLogFile(NULL)
{
	char filename[256];

	std::string pathName = RBX::Log::current()->logFile;
	pathName.erase(pathName.rfind('\\') + 1);

	sprintf(filename, "PacketLog%i.csv", RakNet::GetTime());
	pathName += filename;

	packetLogFile = fopen(pathName.c_str(), "wt");

	if (packetLogFile)
	{
		RBX::StandardOut::singleton()->print(RBX::MESSAGE_INFO, "Logging packets to %s", pathName.c_str());
	}
	else
	{
		RBX::StandardOut::singleton()->print(RBX::MESSAGE_WARNING, "Failed to create log file %s", pathName.c_str());
	}
}

FilePacketLogger::~FilePacketLogger()
{
	if (packetLogFile)
		fclose(packetLogFile);
}

void FilePacketLogger::OnAttach(RakPeerInterface* peer)
{
	PacketLogger::OnAttach(peer);
	LogHeader();
}

void FilePacketLogger::WriteLog(const char* str)
{
	if (packetLogFile)
		fputs(str, packetLogFile);
}

namespace RBX
{
	namespace Network
	{
		const char* const sMarker = "NetworkMarker";
		const char* const sPeer = "NetworkPeer";

		Peer::Peer()
			: profilePacketsThread(new Profiling::ThreadProfiler("Packets Thread")),
			  rakPeer(new RakPeer)
		{
			rakPeer->AttachPlugin(this);
		}

		Peer::~Peer() 
		{
			rakPeer->DetachPlugin(this);
		}

		void Peer::onEvent(const RunService* source, Heartbeat event)
		{
			double tick = G3D::System::getTick() + event.step / 5.0;

			do
			{
				Packet* receivedPacket = rakPeer->Receive();
				if (receivedPacket)
					rakPeer->DeallocatePacket(receivedPacket);
				else
					break;
			}
			while (G3D::System::getTick() < tick);

			for_eachChild(&checkDisconnect);
		}

		RakPeerInterface* Peer::peerInterface()
		{
			return rakPeer.get();
		}

		void Peer::Update(RakPeerInterface* peer)
		{
			RBXASSERT(peer == rakPeer.get());

			profilePacketsThread->sample(static_cast<ExtractorHack*>(peer)->getProcessPacketsThreadHandle());
			PluginInterface::Update(peer); // TODO: blank function shared by multiple symbols. is this the correct one?
		}

		void Peer::updateLogger()
		{
			if (!NetworkSettings::singleton().logPackets)
			{
				logger.reset();
			}
			else if (!logger)
			{
				logger.reset(new FilePacketLogger(this));
				rakPeer->AttachPlugin(logger.get());
			}
		}

		void Peer::updateNetworkSimulator()
		{
			rakPeer->ApplyNetworkSimulator(
				NetworkSettings::singleton().maxSendBPS, 
				NetworkSettings::singleton().minExtraPing,
				NetworkSettings::singleton().extraPingVariance
			);
		}

		void Peer::onServiceProvider(const ServiceProvider* oldProvider, const ServiceProvider* newProvider)
		{
			Stats::StatsService* oldStats = ServiceProvider::find<Stats::StatsService>(oldProvider);
			if (oldStats)
			{
				boost::shared_ptr<Stats::Item> network = shared_from_polymorphic_downcast<Stats::Item>(oldStats->findFirstChildByName("Network"));
				if (network)
					network->setParent(NULL);
			}

			Notifier<RunService, Heartbeat>::disconnect(ServiceProvider::find<RunService>(oldProvider), this);

			Instance::onServiceProvider(oldProvider, newProvider);

			Notifier<RunService, Heartbeat>::connect(ServiceProvider::find<RunService>(newProvider), this);

			Stats::StatsService* newStats = ServiceProvider::find<Stats::StatsService>(newProvider);
			if (newStats)
			{
				RBXASSERT(!shared_from_polymorphic_downcast<Stats::Item>(newStats->findFirstChildByName("Network")));

				boost::shared_ptr<Stats::Item> network = Creatable::create<Stats::Item>();
				network->setName("Network");
				network->setParent(newStats);
				network->createBoundChildItem(*profilePacketsThread);
			}
		}

		const char* const sReplicator = "NetworkReplicator";

		Replicator::Replicator(SystemAddress remotePlayerId, RakPeerInterface* peer)
			: lastSendTime(G3D::System::getLocalTime()),
			  lastCharacterSendTime(G3D::System::getLocalTime()),
			  profileReplication(new Profiling::CodeProfiler("Replication")),
			  profileDataListening(new Profiling::CodeProfiler("Data Listening")),
			  profileDataIn(new Profiling::CodeProfiler("Data In")),
			  profileDataOut(new Profiling::CodeProfiler("Data Out")),
			  profilePhysicsIn(new Profiling::CodeProfiler("Physics In")),
			  profilePhysicsOut(new Profiling::CodeProfiler("Physics Out")),
			  remotePlayerId(remotePlayerId),
			  peer(peer),
			  disconnected(false),
			  receivedGlobals(false),
			  sendPhysicsEnabled(false),
			  players(NULL),
			  deserializeProperty(NULL),
			  removingInstance(NULL)
		{
			peer->AttachPlugin(this);
			setName(remotePlayerId.ToString(true));

			profileDataListening->parent = profileReplication.get();
			profileDataIn->parent = profileReplication.get();
			profileDataOut->parent = profileReplication.get();
			profilePhysicsIn->parent = profileReplication.get();
			profilePhysicsOut->parent = profileReplication.get();
		}

		Replicator::~Replicator()
		{
			if (peer)
				peer->DetachPlugin(this);
		}

		bool Replicator::wantReplicate(const Instance* source) const
		{
			return dynamic_cast<const Camera*>(source) == NULL ? true : false;
		}

		bool Replicator::canSendItems()
		{
			return receivedGlobals;
		}

		void Replicator::closeConnection()
		{
			peer->CloseConnection(remotePlayerId, true);
			setParent(NULL);
		}

		Player* Replicator::findTargetPlayer()
		{
			return players ? players->getLocalPlayer() : NULL;
		}

		Mechanism* Replicator::findTargetPlayerCharacterMechanism()
		{
			Player* player = findTargetPlayer();

			if (player && player->getCharacter())
			{
				PartInstance* part = player->getCharacter()->getPrimaryPart();

				if (part)
					return Mechanism::getMechanismFromPrimitive(part->getPrimitive());
			}
			
			return NULL;
		}

		bool Replicator::isSerializePending(const Instance* instance) const
		{
			return pendingNewInstances.find(instance) != pendingNewInstances.end();
		}

		void Replicator::disconnectAllPropertyChangedConnections()
		{
			while (propertyChangedConnections.size() > 0)
			{
				propertyChangedConnections.begin()->second.disconnect();
				propertyChangedConnections.erase(propertyChangedConnections.begin());
			}
		}

		void Replicator::requestCharacter()
		{
			RakNet::BitStream bitStream;

			bitStream << (unsigned char)ID_REQUEST_CHARACTER;

			Player* player = findTargetPlayer();
			if (!player)
				throw std::runtime_error("Attempting to send a Character request without a local Player");

			serializeId(bitStream, player);

			if (NetworkSettings::singleton().printInstances)
			{
				Guid::Data id;
				player->getGuid().extract(id);

				StandardOut::singleton()->print(MESSAGE_INFO, "Replicator: Requesting character for %s", id.readableString(4).c_str());
			}

			peer->Send(&bitStream, MEDIUM_PRIORITY, RELIABLE_ORDERED, 0, remotePlayerId, false);
		}

		void Replicator::connectPropertyChanged(boost::shared_ptr<Instance> instance)
		{
			if (propertyChangedConnections.find(instance) == propertyChangedConnections.end())
			{
				propertyChangedConnections[instance] = Instance::event_propertyChanged.connect(instance.get(), boost::bind(&Replicator::onPropertyChanged, this, instance, _1));
			}
		}

		void Replicator::disconnectPropertyChanged(boost::shared_ptr<Instance> instance)
		{
			std::map<boost::shared_ptr<Instance>, boost::signals::connection>::iterator iter = propertyChangedConnections.find(instance);

			if (iter != propertyChangedConnections.end())
			{
				iter->second.disconnect();
				propertyChangedConnections.erase(iter);
			}
		}

		void Replicator::deleteDisconnectInstances()
		{
			std::set<boost::weak_ptr<Instance>>::iterator iter = deleteOnDisconnectInstances.begin();
			std::set<boost::weak_ptr<Instance>>::iterator end = deleteOnDisconnectInstances.end();

			for (; iter != end; iter++)
			{
				boost::shared_ptr<Instance> instance = iter->lock();
				if (instance)
					instance->setParent(NULL);
			}

			deleteOnDisconnectInstances.clear();
		}

		bool Replicator::isInReplicationScope(const Instance* instance) const
		{
			std::vector<Instance*>::const_iterator begin = replicationContainers.begin();
			std::vector<Instance*>::const_iterator end = replicationContainers.end();

			if (std::find_if(begin, end, boost::bind(&Instance::isDescendentOf, instance, _1)) != end)
			{
				return true;
			}
			else
			{
				return std::find(begin, end, instance) != end ? true : false;
			}
		}

		// both this and the delete variant are inlined, so they are technically guesses
		// 2013 symbols suggest that this is most likely how they were written
		bool Replicator::removeFromPendingNewInstances(const Instance* instance)
		{
			size_t erased = pendingNewInstances.erase(instance);
			return erased != 0;
		}

		bool Replicator::removeFromPendingDeleteInstances(const Instance* instance)
		{
			size_t erased = pendingDeleteInstances.erase(instance);
			return erased != 0;
		}

		void Replicator::readInstanceDelete(RakNet::BitStream& inBitstream)
		{
			Guid::Data id;
			Instance* instance;

			if (deserializeInstanceRef(inBitstream, instance, id))
			{
				boost::shared_ptr<Instance> hold = shared_from(instance);
				RBXASSERT(instance);

				if (NetworkSettings::singleton().printInstances)
				{
					StandardOut::singleton()->print(
						MESSAGE_INFO,
						"Replication: %s >> ~%s:%d",
						remotePlayerId.ToString(),
						instance->getClassName().c_str(),
						instance->getGuid().readableString(4).c_str()
					);
				}

				disconnectPropertyChanged(shared_from(instance));
				removeFromPendingNewInstances(instance);

				RBXASSERT(!removingInstance);
				
				ScopedAssign<Instance*> assign(removingInstance, instance);
				instance->setParent(NULL);
				removeFromPendingDeleteInstances(instance);
			}
			else
			{
				if (NetworkSettings::singleton().printInstances)
				{
					StandardOut::singleton()->print(MESSAGE_INFO, "Replication %s >> ~???", remotePlayerId.ToString());
				}
			}

			resolvePendingBindings(NULL, id);
		}

		void Replicator::readMarker(RakNet::BitStream& inBitstream)
		{
			long markerId;
			inBitstream >> markerId;

			if (NetworkSettings::singleton().printInstances)
			{
				StandardOut::singleton()->print(MESSAGE_INFO, "Received marker %d from %s", (int)markerId, remotePlayerId.ToString());
			}

			RBXASSERT(reinterpret_cast<Marker*>(markerId) == incomingMarkers.front().get());

			Marker::event_Returned.fire(incomingMarkers.front().get());
			incomingMarkers.pop();
		}

		boost::shared_ptr<Reflection::DescribedBase> Replicator::sendMarker()
		{
			boost::shared_ptr<Marker> marker = Marker::newMarker();

			RakNet::BitStream bitStream;
			bitStream << (unsigned char)ID_REQUEST_MARKER;
			bitStream << marker->id();

			if (NetworkSettings::singleton().printInstances)
			{
				StandardOut::singleton()->print(MESSAGE_INFO, "Replicator: Requesting Marker %d of %s", (int)marker->id(), remotePlayerId.ToString());
			}

			incomingMarkers.push(marker);
			peer->Send(&bitStream, HIGH_PRIORITY, RELIABLE, 0, remotePlayerId, false);

			return marker;
		}

		void Replicator::sendPhysicsData(RakNet::BitStream& bitStream, const Mechanism& mechanism)
		{
			std::set<Assembly*>::const_iterator it;

			for (it = mechanism.getAssemblies().begin(); it != mechanism.getAssemblies().end(); it++)
			{
				sendPhysicsData(bitStream, **it);
			}
		}

		bool Replicator::sendPhysicsPacket()
		{
			if (!sendPhysicsEnabled)
			{
				return false;
			}
			else if (!peer->GetStatistics(remotePlayerId)) // TODO: vtable offset does not match due to missing function in RakPeerInterface
			{
				return false;
			}
			else
			{
				Profiling::Mark mark(*profilePhysicsOut, false);
				JobSender jobSender(*this, peer);

				Workspace* workspace = ServiceProvider::find<Workspace>(this);
				if (workspace)
				{
					SimJobStage& sim = workspace->getWorld()->getSimJobStage();
					Mechanism* mech = findTargetPlayerCharacterMechanism();
					if (mech)
					{
						G3D::RealTime t = G3D::System::getLocalTime();
						if (t > lastCharacterSendTime + 0.1)
						{
							jobSender.setPacketPriority(MEDIUM_PRIORITY);
							jobSender.report(*mech);
							jobSender.setPacketPriority(MEDIUM_PRIORITY);

							lastCharacterSendTime = t;
						}
						else
						{
							mech = NULL;
						}
					}

					sim.reportMechanisms(jobSender, jobStagePos, mech);
				}

				return jobSender.sentPacket;
			}
		}

		bool Replicator::sendItems()
		{
			if (!canSendItems())
			{
				return false;
			}
			else
			{
				Profiling::Mark mark(*profileDataOut, false);
				ItemSender sender(*this, peer);

				while (pendingItems.size() > 0)
				{
					boost::shared_ptr<Item> item = pendingItems.front();

					if (item)
					{
						if (!sender.send(*item))
							break;
					}

					pendingItems.pop_front();
				}

				return sender.sentItems;
			}
		}

		const Instance* Replicator::getDefault(const Name& className)
		{
			Security::Impersonator impersonate(Security::Replicator);

			std::map<const Name*, boost::shared_ptr<Instance>>::iterator iter = defaultObjects.find(&className);

			if (iter == defaultObjects.end())
			{
				boost::shared_ptr<Instance> instance = AbstractFactoryProduct::create(className);

				if (!instance)
				{
					StandardOut::singleton()->print(MESSAGE_ERROR, "Replication: Can\'t create default object of type %s", className.c_str());
				}

				defaultObjects[&className] = instance;
				return instance.get();
			}
			else
			{
				return iter->second.get();
			}
		}

		SharedStringDictionary& Replicator::getSharedDictionary(const Reflection::PropertyDescriptor& descriptor)
		{
			std::map<const Reflection::PropertyDescriptor*, boost::shared_ptr<SharedStringDictionary>>::iterator iter = strings.find(&descriptor);

			if (iter == strings.end())
			{
				boost::shared_ptr<SharedStringDictionary> result(new SharedStringDictionary);

				strings[&descriptor] = result;
				return *result;
			}
			else
			{
				return *iter->second;
			}
		}

		void Replicator::receiveData(Packet* packet)
		{
			Profiling::Mark mark(*profileDataIn, false);

			RakNet::BitStream inBitstream(packet->data, packet->length, false);
			inBitstream.IgnoreBits(8);

			Security::Impersonator impersonate(Security::Replicator);

			while (true)
			{
				Item::ItemType itemType;
				Item::readItemType(inBitstream, itemType);
				
				switch (itemType)
				{
				case Item::ItemTypeDelete:
					readInstanceDelete(inBitstream);
					break;
				case Item::ItemTypeNew:
					readInstanceNew(inBitstream);
					break;
				case Item::ItemTypeChangeProperty:
					readChangedProperty(inBitstream);
					break;
				case Item::ItemTypeMarker:
					readMarker(inBitstream);
					break;
				case Item::ItemTypeEnd:
					return;
				}
			}
		}

		//99% match
		void Replicator::Update(RakPeerInterface* peer)
		{
			PluginInterface::Update(peer);

			if (getParent())
			{
				Profiling::Mark mark(*profileReplication, false);

				RakNetStatistics* statistics = peer->GetStatistics(remotePlayerId);

				if (statistics)
				{
					G3D::RealTime t = G3D::System::getLocalTime();

					if (1.0f / NetworkSettings::singleton().sendRate + lastSendTime < t)
					{
						int maxBuffer = NetworkSettings::singleton().maxDataModelSendBuffer;
						int sendBuffer = statistics->messageSendBuffer[MEDIUM_PRIORITY] + statistics->messageSendBuffer[HIGH_PRIORITY];

						if (maxBuffer - sendBuffer >= 2 && !statistics->bandwidthExceeded)
						{
							sendPhysicsPacket();
							sendItems();
							lastSendTime = t;
						}
					}

					if (NetworkSettings::singleton().printPacketBuffer)
					{
						size_t sendBuffer = statistics->messageSendBuffer[MEDIUM_PRIORITY] + statistics->messageSendBuffer[HIGH_PRIORITY] * 2;
						size_t maxBuffer = NetworkSettings::singleton().maxDataModelSendBuffer;

						if (sendBuffer > maxBuffer)
						{
							StandardOut::singleton()->print(MESSAGE_WARNING, "SendBuffer = %d", sendBuffer);
						}
						else if (sendBuffer > 0)
						{
							StandardOut::singleton()->print(MESSAGE_INFO, "SendBuffer = %d", sendBuffer);
						}
					}
				}
			}
		}

		void Replicator::createStatsItems(Stats::StatsService* stats)
		{
			if (statsItem)
			{
				statsItem->setParent(NULL);
				statsItem.reset();
			}

			if (stats)
			{
				boost::shared_ptr<Stats::Item> network = shared_from_polymorphic_downcast<Stats::Item>(stats->findFirstChildByName("Network"));

				if (network)
				{
					statsItem = Creatable::create<ReplicatorStatsItem>(shared_from(this), peer->GetStatistics(remotePlayerId));
					statsItem->setName(getName());
					statsItem->setParent2(network);
				}
			}
		}

		bool Replicator::isChildOfPendingDeleteInstance(const Instance* instance) const
		{
			while (instance = instance->getParent())
			{
				if (pendingDeleteInstances.find(instance) != pendingDeleteInstances.end())
					return true;
			}

			return false;
		}

		void Replicator::onPropertyChanged(boost::shared_ptr<Instance> instance, const Reflection::PropertyDescriptor* descriptor)
		{
			Profiling::Mark mark(*profileReplication, false);
			Profiling::Mark mark2(*profileDataListening, false);

			if (instance.get() != removingInstance)
			{
				bool isDeserializeProperty = false;

				if (deserializeProperty)
				{
					Reflection::Property prop(*descriptor, instance.get());
					if (prop == *deserializeProperty)
						isDeserializeProperty = true;
				}
				
				if (!isDeserializeProperty && (descriptor->canStreamWrite() || descriptor == &Instance::propParent) && !isSerializePending(instance.get()))
				{
					// ideally this should also be a ConstProperty/Property but i couldnt get the constructor to inline with it
					const DescribedBase* inst = static_cast<DescribedBase*>(instance.get());
					RBXASSERT(descriptor->isMemberOf(inst));

					Player* targetPlayer = findTargetPlayer();

					if (targetPlayer && targetPlayer->getCharacter() && instance->isDescendentOf(targetPlayer->getCharacter()))
					{
						pendingItems.push_front(boost::shared_ptr<Item>(new ChangePropertyItem(*this, instance, *descriptor)));
					}
					else
					{
						pendingItems.push_back(boost::shared_ptr<Item>(new ChangePropertyItem(*this, instance, *descriptor)));
					}
				}
			}
		}

		bool Replicator::remoteDeleteOnDisconnect(const Instance* instance) const
		{
			if (instance->isDescendentOf(players))
				return true;

			if (instance == Players::findLocalCharacter(instance))
				return true;

			return false;
		}

		void Replicator::onServiceProvider(const ServiceProvider* oldProvider, const ServiceProvider* newProvider)
		{
			Instance* oldLighting = ServiceProvider::create<Lighting>(oldProvider);
			if (oldLighting)
				disconnectPropertyChanged(shared_from(oldLighting));

			disconnectAllPropertyChangedConnections();
			pendingItems.clear();
			replicationContainers.clear();

			Instance::onServiceProvider(oldProvider, newProvider);

			createStatsItems(ServiceProvider::find<Stats::StatsService>(newProvider));

			replicationContainers.push_back(ServiceProvider::create<StarterPackService>(newProvider));
			replicationContainers.push_back(ServiceProvider::find<Workspace>(newProvider));
			replicationContainers.push_back(ServiceProvider::create<JointsService>(newProvider));

			Players* players = ServiceProvider::create<Players>(newProvider);
			this->players = players;

			replicationContainers.push_back(players);
			replicationContainers.push_back(ServiceProvider::create<Lighting>(newProvider));
			replicationContainers.push_back(ServiceProvider::create<Teams>(newProvider));

			Instance* newLighting = ServiceProvider::create<Lighting>(newProvider);
			if (newLighting)
			{
				connectPropertyChanged(shared_from(newLighting));
				pendingItems.push_back(boost::shared_ptr<Item>(new NewInstanceItem(*this, shared_from(newLighting))));
			}

			connectToReplicationContainers();

			if (!newProvider)
			{
				if (peer)
				{
					peer->DetachPlugin(this);
					peer = NULL;
				}
				deleteDisconnectInstances();
			}
		}

		void Replicator::connectToReplicationContainers()
		{
			std::vector<boost::signals::connection>::iterator dEnd = replicationContainerConnections.end();

			for (std::vector<boost::signals::connection>::iterator it = replicationContainerConnections.begin(); it != dEnd; it++)
			{
				it->disconnect();
			}

			replicationContainerConnections.clear();

			std::vector<Instance*>::iterator cEnd = replicationContainers.end();

			for (std::vector<Instance*>::iterator it = replicationContainers.begin(); it != cEnd; it++)
			{
				if (*it && wantReplicate(*it))
				{
					replicationContainerConnections.push_back(Instance::event_descendentAdded.connect(*it, boost::bind(&Replicator::onDescendentAdded, this, _1)));
					replicationContainerConnections.push_back(Instance::event_descendentRemoving.connect(*it, boost::bind(&Replicator::onDescendentRemoving, this, _1)));
					(*it)->visitDescendents(boost::bind(&Replicator::onDescendentAdded, this, _1));
				}
			}
		}

		void Replicator::onDescendentAdded(boost::shared_ptr<Instance> descendent)
		{
			Profiling::Mark mark(*profileReplication, false);
			Profiling::Mark mark2(*profileDataListening, false);

			RBXASSERT(descendent.get() != removingInstance);

			if (!wantReplicate(descendent.get()))
				return;

			connectPropertyChanged(descendent);

			if (removeFromPendingDeleteInstances(descendent.get()))
			{
				pendingItems.push_back(boost::shared_ptr<Item>(new ChangePropertyItem(*this, descendent, Instance::propParent)));
				return;
			}

			bool associatedWithThis = false;
			
			{
				Replicator** associatedReplicator;
				if (descendent->association().find<Replicator*>(associatedReplicator))
				{
					associatedWithThis = *associatedReplicator == this;
				}
			}

			if (!associatedWithThis)
			{
				if (!deserializeProperty || deserializeProperty->getInstance() != descendent.get())
				{
					Player* targetPlayer = findTargetPlayer();
					if (targetPlayer && targetPlayer->getCharacter() && descendent->isDescendentOf(targetPlayer->getCharacter()))
					{
						pendingItems.push_front(boost::shared_ptr<Item>(new NewInstanceItem(*this, descendent)));
					}
					else
					{
						pendingItems.push_back(boost::shared_ptr<Item>(new NewInstanceItem(*this, descendent)));
					}
				}
			}
		}

		void Replicator::onDescendentRemoving(boost::shared_ptr<Instance> descendent)
		{
			Profiling::Mark mark(*profileReplication, false);
			Profiling::Mark mark2(*profileDataListening, false);

			disconnectPropertyChanged(descendent);
			deleteOnDisconnectInstances.erase(descendent);

			bool success = removeFromPendingNewInstances(descendent.get());

			if (!success)
			{
				bool removing = false;

				if (removingInstance)
				{
					if (descendent.get() == removingInstance || descendent->isDescendentOf(removingInstance))
						removing = true;
				}

				if (!removing && !isChildOfPendingDeleteInstance(descendent.get()))
				{
					pendingItems.push_back(boost::shared_ptr<Item>(new DeleteInstanceItem(*this, descendent)));
				}
			}
		}

		void Replicator::Item::readItemType(RakNet::BitStream& stream, ItemType& value)
		{
			value = ItemTypeEnd;

			stream.ReadBits((unsigned char*)&value, 2, true);

			if (value < ItemTypeDelete || value > ItemTypeChangeProperty) // neither of Delete, New, ChangeProperty
			{
				stream.Read(value);
			}
		}

		void Replicator::Item::writeItemType(RakNet::BitStream& stream, ItemType value)
		{
			if (value >= ItemTypeDelete && value <= ItemTypeChangeProperty) // Delete, New, ChangeProperty
			{
				stream.WriteBits((unsigned char*)&value, 2, true);
			}
			else
			{
				unsigned char zero = 0;
				stream.WriteBits(&zero, 2, true);
				stream.Write(value);
			}
		}

		Replicator::ItemSender::ItemSender(Replicator& replicator, RakPeerInterface* peer)
			: replicator(replicator),
			  peer(peer),
			  maxStreamSize(G3D::iRound(NetworkSettings::singleton().dataPacketSize * (peer->GetMTUSize(replicator.remotePlayerId) - 128))),
			  sentItems(false)
		{
		}

		Replicator::ItemSender::~ItemSender()
		{
			if (bitStream.GetNumberOfBitsUsed() > 0)
			{
				Item::writeItemType(bitStream, Item::ItemTypeEnd);
				peer->Send(&bitStream, MEDIUM_PRIORITY, RELIABLE_ORDERED, 0, replicator.remotePlayerId, false);
				bitStream.Reset();
			}
		}

		bool Replicator::ItemSender::send(Item& item)
		{
			if (bitStream.GetNumberOfBytesUsed() < maxStreamSize)
			{
				if (bitStream.GetNumberOfBitsUsed() == 0)
				{
					bitStream << (unsigned char)ID_DATA;
				}

				item.write(bitStream);
				sentItems = true;

				return true;
			}
			else
			{
				return false;
			}
		}

		Replicator::JobSender::JobSender(Replicator& replicator, RakPeerInterface* peer)
			: replicator(replicator),
			  peer(peer),
			  firstA(NULL),
			  firstM(NULL),
			  packetPriority(MEDIUM_PRIORITY),
			  sentPacket(false),
			  hasOpenPacket(false),
			  bitStream(1364) // what
		{
		}

		Replicator::JobSender::~JobSender()
		{
			if (hasOpenPacket)
			{
				closePacket();
			}
		}

		void Replicator::JobSender::setPacketPriority(PacketPriority packetPriority)
		{
			if (this->packetPriority != packetPriority)
			{
				closePacket();
				this->packetPriority = packetPriority;
			}
		}

		void Replicator::JobSender::closePacket()
		{
			replicator.serializeId(bitStream, NULL);
			peer->Send(&bitStream, packetPriority, UNRELIABLE, 0, replicator.remotePlayerId, false);
			hasOpenPacket = false;
		}

		bool Replicator::JobSender::report(const Mechanism& m)
		{
			if (!hasOpenPacket)
			{
				bitStream.Reset();

				bitStream << (unsigned char)ID_TIMESTAMP;
				bitStream << RakNet::GetTime();
				bitStream << (unsigned char)ID_PHYSICS;

				hasOpenPacket = true;
				sentPacket = true;
			}

			replicator.sendPhysicsData(bitStream, m);
			replicator.serializeId(bitStream, NULL);

			return bitStream.GetNumberOfBytesUsed() < 1364u;
		}

		void Replicator::MarkerItem::write(RakNet::BitStream& bitStream)
		{
			writeItemType(bitStream, ItemTypeMarker);
			bitStream << (int)id;

			if (NetworkSettings::singleton().printInstances)
			{
				StandardOut::singleton()->print(MESSAGE_INFO, "Replication: Sending marker %d to %s", id, replicator.remotePlayerId.ToString());
			}

			replicator.onSentMarker(id);
		}

		Replicator::ReplicatorStatsItem::ReplicatorStatsItem(const boost::shared_ptr<Replicator>& replicator, const RakNetStatistics* statistics)
			: replicator(replicator),
			  statistics(statistics),
			  instanceCount(0),
			  instanceBits(0)
		{
			bps = createChildItem("Bytes/s");
			bps->createBoundChildItem<bool>("Bandwidth Exceeded", statistics->bandwidthExceeded);

			packetLoss = bps->createChildItem("Packet Loss");
			ping = createChildItem("Ping");

			Item* rep = createBoundChildItem(*replicator->profileReplication);

			rep->createBoundChildItem(*replicator->profileDataListening);
			rep->createBoundChildItem(*replicator->profileDataOut);
			rep->createBoundChildItem(*replicator->profilePhysicsOut);
			rep->createBoundChildItem(*replicator->profileDataIn);
			rep->createBoundChildItem(*replicator->profilePhysicsIn);

			instanceSize = rep->createChildItem("Instance size (In)");
			waitingRefs = createChildItem("Waiting Refs");
		}

		void Replicator::ReplicatorStatsItem::update()
		{
			if (replicator->peer)
			{
				bps->formatMem((unsigned)statistics->bitsPerSecond / 8);

				ping->formatValue(
					replicator->peer->GetLastPing(replicator->remotePlayerId),
					"%d avg:%d best:%d",
					replicator->peer->GetLastPing(replicator->remotePlayerId),
					replicator->peer->GetAveragePing(replicator->remotePlayerId),
					replicator->peer->GetLowestPing(replicator->remotePlayerId)
				);

				waitingRefs->formatValue(replicator->numWaitingRefs());

				float ratio = (float)statistics->messagesTotalBitsResent / statistics->totalBitsSent;
				packetLoss->formatValue(ratio, "%.1g%%", ratio * 100.0);

				instanceSize->formatMem(instanceCount != 0 ? instanceBits / (instanceCount * 8) : 0);
			}
		}

		Replicator::ChangePropertyItem::ChangePropertyItem(Replicator& replicator, const boost::shared_ptr<const Instance>& instance, const Reflection::PropertyDescriptor& desc)
			: Item(replicator),
			  instance(instance),
			  desc(desc)
		{
		}

		void Replicator::ChangePropertyItem::write(RakNet::BitStream& bitStream)
		{
			if (replicator.isInReplicationScope(instance.get()))
			{
				writeItemType(bitStream, ItemTypeChangeProperty);

				const Name& descName = desc.name;

				replicator.serializeId(bitStream, instance.get());

				SharedStringDictionary& r = replicator.propNames;

				r.send(bitStream, descName.toString());

				if (NetworkSettings::singleton().printProperties)
				{
					StandardOut::singleton()->print(
						MESSAGE_INFO, 
						"Replication: %s << %s:%s.%s", 
						replicator.remotePlayerId.ToString(true), 
						instance->getClassName().c_str(),
						instance->getGuid().readableString(4).c_str(),
						descName.c_str()
					);
				}

				replicator.serializeValue(Reflection::ConstProperty(desc, instance.get()), true, bitStream);
			}
		}

		Replicator::NewInstanceItem::NewInstanceItem(Replicator& replicator, const boost::shared_ptr<Instance>& instance)
			: Item(replicator),
			  instance(instance)
		{
			replicator.pendingNewInstances.insert(instance.get());
		}

		Replicator::DeleteInstanceItem::DeleteInstanceItem(Replicator& replicator, const boost::shared_ptr<const Instance>& instance)
			: Item(replicator),
			  instance(instance)
		{
			replicator.pendingDeleteInstances.insert(instance.get());
		}

		void Replicator::DeleteInstanceItem::write(RakNet::BitStream& bitStream)
		{
			size_t erased = replicator.pendingDeleteInstances.erase(instance.get());
			if (erased == 0)
				return;

			if (!instance.get())
			{
				StandardOut::singleton()->print(MESSAGE_ERROR, "Replication: %s << ~NULL", replicator.remotePlayerId.ToString(true));
				return;
			}
			
			try 
			{
				writeItemType(bitStream, ItemTypeDelete);
				replicator.serializeId(bitStream, instance.get());

				if (NetworkSettings::singleton().printInstances)
				{
					StandardOut::singleton()->print(
						MESSAGE_INFO,
						"Replication: %s << ~%s:%s",
						replicator.remotePlayerId.ToString(true),
						instance->getClassName().c_str(),
						instance->getGuid().readableString(4).c_str()
					);
				}
			}
			catch (std::runtime_error& e)
			{
				StandardOut::singleton()->print(
					MESSAGE_ERROR,
					"Replication: %s << ~%s, %s",
					replicator.remotePlayerId.ToString(true),
					instance->getClassName().c_str(),
					e.what()
				);
			}
		}

		void Replicator::deserializeValue(RakNet::BitStream& inBitStream, bool lengthIncluded, Reflection::Property& property)
		{
			if (lengthIncluded)
			{
				ValueType output = ValueType_nil;
				inBitStream.ReadBits((unsigned char*)&output, 4);
			}

			if (property.getDescriptor().type == Reflection::Type::singleton<std::string>())
			{
				getSharedDictionary(property.getDescriptor()).deserializeString(property, inBitStream);
			}
			else if (property.getDescriptor().type == Reflection::Type::singleton<bool>())
			{
				deserialize<bool>(property, inBitStream);
			}
			else if (property.getDescriptor().type == Reflection::Type::singleton<int>())
			{
				deserialize<int>(property, inBitStream);
			}
			else if (property.getDescriptor().type == Reflection::Type::singleton<float>())
			{
				deserialize<float>(property, inBitStream);
			}
			else if (property.getDescriptor().type == Reflection::Type::singleton<BrickColor>())
			{
				deserialize<BrickColor>(property, inBitStream);
			}
			else if (property.getDescriptor().type == Reflection::Type::singleton<G3D::Color3>())
			{
				deserialize<G3D::Color3>(property, inBitStream);
			}
			else if (property.getDescriptor().type == Reflection::Type::singleton<G3D::Vector3>())
			{
				if (property.getDescriptor() == PartInstance::prop_Size)
				{
					G3D::Vector3 value;
					readBrickVector(inBitStream, value);
					property.setValue<G3D::Vector3>(value);
				}
				else
				{
					deserialize<G3D::Vector3>(property, inBitStream);
				}
			}
			else if (property.getDescriptor().type == Reflection::Type::singleton<G3D::CoordinateFrame>())
			{
				deserialize<G3D::CoordinateFrame>(property, inBitStream);
			}
			else if (dynamic_cast<const Reflection::EnumPropertyDescriptor*>(&property.getDescriptor()))
			{
				deserializeEnum(property, inBitStream);
			}
			else if (dynamic_cast<const Reflection::RefPropertyDescriptor*>(&property.getDescriptor()))
			{
				deserializeRef(property, inBitStream);
			}
			else if (property.getDescriptor().type == Reflection::Type::singleton<ContentId>())
			{
				deserialize<ContentId>(property, inBitStream);
			}
			else
			{
				RBXASSERT(false);
			}
		}

		void Replicator::serializeValue(const Reflection::ConstProperty& property, bool includeLength, RakNet::BitStream& outBitStream)
		{
			if (property.getDescriptor().type == Reflection::Type::singleton<std::string>())
			{
				writeValueType(includeLength, ValueType_string, outBitStream);
				getSharedDictionary(property.getDescriptor()).serializeString(property, outBitStream);
			}
			else if (property.getDescriptor().type == Reflection::Type::singleton<bool>())
			{
				writeValueType(includeLength, ValueType_bool, outBitStream);
				serialize<bool>(property, outBitStream);
			}
			else if (property.getDescriptor().type == Reflection::Type::singleton<int>())
			{
				writeValueType(includeLength, ValueType_int, outBitStream);
				serialize<int>(property, outBitStream);
			}
			else if (property.getDescriptor().type == Reflection::Type::singleton<float>())
			{
				writeValueType(includeLength, ValueType_float, outBitStream);
				serialize<float>(property, outBitStream);
			}
			else if (property.getDescriptor().type == Reflection::Type::singleton<BrickColor>())
			{
				writeValueType(includeLength, ValueType_BrickColor, outBitStream);
				serialize<BrickColor>(property, outBitStream);
			}
			else if (property.getDescriptor().type == Reflection::Type::singleton<G3D::Color3>())
			{
				writeValueType(includeLength, ValueType_Color3, outBitStream);
				serialize<G3D::Color3>(property, outBitStream);
			}
			else if (property.getDescriptor().type == Reflection::Type::singleton<G3D::Vector3>())
			{
				if (property.getDescriptor() == PartInstance::prop_Size)
				{
					writeValueType(includeLength, ValueType_BrickVector, outBitStream);
					writeBrickVector(outBitStream, property.getValue<G3D::Vector3>());
				}
				else
				{
					writeValueType(includeLength, ValueType_Vector3, outBitStream);
					serialize<G3D::Vector3>(property, outBitStream);
				}
			}
			else if (property.getDescriptor().type == Reflection::Type::singleton<G3D::CoordinateFrame>())
			{
				writeValueType(includeLength, ValueType_CoordinateFrame, outBitStream);
				serialize<G3D::CoordinateFrame>(property, outBitStream);
			}
			else if (dynamic_cast<const Reflection::EnumPropertyDescriptor*>(&property.getDescriptor()))
			{
				writeValueType(includeLength, ValueType_Enum, outBitStream);
				serializeEnum(property, outBitStream);
			}
			else if (dynamic_cast<const Reflection::RefPropertyDescriptor*>(&property.getDescriptor()))
			{
				writeValueType(includeLength, ValueType_Ref, outBitStream);
				serializeRef(property, outBitStream);
			}
			else if (property.getDescriptor().type == Reflection::Type::singleton<ContentId>())
			{
				writeValueType(includeLength, ValueType_ContentId, outBitStream);
				serialize<ContentId>(property, outBitStream);
			}
			else
			{
				RBXASSERT(false);
			}
		}

		PluginReceiveResult Replicator::OnReceive(RakPeerInterface* peer, Packet* packet)
		{
			RBXASSERT(this->peer == peer);
			if (packet->systemAddress == remotePlayerId)
			{
				Profiling::Mark mark(*profileReplication, false);

				try
				{
					switch(packet->data[0])
					{
					case ID_TIMESTAMP:
						{
							return OnReceive_ID_TIMESTAMP(packet);
						}
					case ID_CONNECTION_LOST:
						{
							StandardOut::singleton()->print(MESSAGE_WARNING, "Lost connection to %s\n", packet->systemAddress.ToString());
							event_Disconnection.fire(this, packet->systemAddress.ToString(), true);
							disconnected = true;
							return RR_CONTINUE_PROCESSING;
						}
					case ID_DISCONNECTION_NOTIFICATION:
						{
							StandardOut::singleton()->print(MESSAGE_INFO, "Disconnect from %s", packet->systemAddress.ToString());
							event_Disconnection.fire(this, packet->systemAddress.ToString(), false);
							disconnected = true;
							return RR_CONTINUE_PROCESSING;
						}
					case ID_DATA:
						{
							receiveData(packet);
							return RR_STOP_PROCESSING_AND_DEALLOCATE;
						}
					case ID_REQUEST_MARKER:
						{
							RakNet::BitStream inBitstream(packet->data, packet->length, false);
							inBitstream.IgnoreBits(8);

							int id;
							inBitstream >> id;

							pendingItems.push_back(boost::shared_ptr<Item>(new MarkerItem(*this, id)));
							return RR_STOP_PROCESSING_AND_DEALLOCATE;
						}
					case ID_SET_GLOBALS:
						{
							RakNet::BitStream inBitstream(packet->data, packet->length, false);
							inBitstream.IgnoreBits(8);

							std::vector<Instance*>::iterator end = replicationContainers.end();

							for (std::vector<Instance*>::iterator iter = replicationContainers.begin(); iter != end; iter++)
							{
								Guid::Data id;
								deserializeId(inBitstream, id);
								ServiceProvider::create<IdManager>(this)->addInstance(*iter, id);
								resolvePendingBindings(*iter, id);
							}
						}
						receivedGlobals = true;
						return RR_STOP_PROCESSING_AND_DEALLOCATE;
					}
				}
				catch (std::exception& e)
				{
					StandardOut::singleton()->print(MESSAGE_ERROR, "Replicator::OnReceive packet %d: %s", packet->data[0], e.what());
				}
			}

			return RR_CONTINUE_PROCESSING;
		}
	}
}
