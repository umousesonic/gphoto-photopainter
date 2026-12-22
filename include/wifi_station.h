#pragma once

#include <IPAddress.h>
#include <stdint.h>

void configureStationRadio();
bool connectSavedStation(uint32_t timeoutMs);
void rememberConnectedAp();
void applyPublicDns();
void logStationLink();
void prepareStationAfterConnect();
bool tcpReachable(IPAddress ip, uint16_t port, uint32_t timeoutMs = 3000);
bool icmpPing(IPAddress ip, uint32_t count = 3);
