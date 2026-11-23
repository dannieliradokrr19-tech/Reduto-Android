#pragma once
class RakClientInterface;
struct Packet;
void CefSetRakClient(RakClientInterface* client);
void CefHandlePacket(Packet* packet);
void CefSendLibraryInit();
