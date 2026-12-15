#pragma once
// ===========================================================================
//  Template for secrets.h. Copy this file to secrets.h (which git ignores)
//  and put your own network and location in the copy, not here.
// ===========================================================================

// ---- Wi-Fi ----------------------------------------------------------------
#define WIFI_SSID      "your-network"
#define WIFI_PASSWORD  "your-password"

// ---- Local time server ----------------------------------------------------
// An IP address, not a hostname: the clock never does DNS lookups.
// This is the ONLY address the clock ever sends anything to.
#define NTP_SERVER_IP  "192.168.1.1"

// ---- Optional: static IP --------------------------------------------------
// Set to 1 to skip DHCP. Setting STATIC_GATEWAY to "0.0.0.0" gives the clock
// no route off your local subnet at all; that works only if the time server
// is on the same subnet as the clock.
#define USE_STATIC_IP   0
#define STATIC_IP       "192.168.1.50"
#define STATIC_SUBNET   "255.255.255.0"
#define STATIC_GATEWAY  "0.0.0.0"

// ---- Location ----------------------------------------------------------
// Where the clock is, for sunrise and sunset. Longitude is negative west of
// Greenwich. Two decimal places is plenty. Example: New York City.
#define LATITUDE    40.71
#define LONGITUDE  -74.01
