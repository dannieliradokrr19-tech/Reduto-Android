#pragma once
#include "../vendor/raknet/RakClientInterface.h"
#include "../vendor/raknet/Packet.h"

void CefSetRakClient(RakClientInterface* client);
void CefHandlePacket(Packet* packet);
void CefSendLibraryInit();
