/*
 * Copyright (C) 2019 Purism SPC
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <glib-object.h>
#include <gio/gio.h>
#include <NetworkManager.h>
#include <wifi-network.h>

G_BEGIN_DECLS

#define PHOSH_TYPE_WIFI_DEVICE (phosh_wifi_device_get_type())

G_DECLARE_FINAL_TYPE (PhoshWifiDevice, phosh_wifi_device, PHOSH, WIFI_DEVICE, GObject)

#define PHOSH_TYPE_WIFI_MANAGER (phosh_wifi_manager_get_type())

G_DECLARE_FINAL_TYPE (PhoshWifiManager, phosh_wifi_manager, PHOSH, WIFI_MANAGER, GObject)

const char             *phosh_wifi_device_get_iface (PhoshWifiDevice *self);
NMDeviceWifi           *phosh_wifi_device_get_nm_device (PhoshWifiDevice *self);
guint8                  phosh_wifi_device_get_strength (PhoshWifiDevice *self);
const char             *phosh_wifi_device_get_icon_name (PhoshWifiDevice *self);
const char             *phosh_wifi_device_get_ssid (PhoshWifiDevice *self);
gboolean                phosh_wifi_device_get_enabled (PhoshWifiDevice *self);
void                    phosh_wifi_device_set_enabled (PhoshWifiDevice *self, gboolean enabled);
gboolean                phosh_wifi_device_get_present (PhoshWifiDevice *self);
GListStore             *phosh_wifi_device_get_networks (PhoshWifiDevice *self);
gboolean                phosh_wifi_device_is_hotspot_master (PhoshWifiDevice *self);
void                    phosh_wifi_device_set_hotspot_master (PhoshWifiDevice *self,
                                                              gboolean         is_hotspot_master);
void                    phosh_wifi_device_connect_network (PhoshWifiDevice  *self,
                                                           PhoshWifiNetwork *network);
void                    phosh_wifi_device_request_scan (PhoshWifiDevice *self);
gboolean                phosh_wifi_device_get_scanning (PhoshWifiDevice *self);
NMActiveConnectionState phosh_wifi_device_get_state (PhoshWifiDevice *self);
NMActiveConnection     *phosh_wifi_device_get_active_connection (PhoshWifiDevice *self);

PhoshWifiManager  *phosh_wifi_manager_new (void);
guint8             phosh_wifi_manager_get_strength (PhoshWifiManager *self);
const char        *phosh_wifi_manager_get_icon_name (PhoshWifiManager *self);
const char        *phosh_wifi_manager_get_ssid (PhoshWifiManager *self);
gboolean           phosh_wifi_manager_get_enabled (PhoshWifiManager *self);
void               phosh_wifi_manager_set_enabled (PhoshWifiManager *self, gboolean enabled);
gboolean           phosh_wifi_manager_get_present (PhoshWifiManager *self);
GListStore        *phosh_wifi_manager_get_networks (PhoshWifiManager *self);
GListStore        *phosh_wifi_manager_get_devices (PhoshWifiManager *self);
PhoshWifiDevice   *phosh_wifi_manager_get_primary_device (PhoshWifiManager *self);
gboolean           phosh_wifi_manager_is_hotspot_master (PhoshWifiManager *self);
void               phosh_wifi_manager_set_hotspot_master (PhoshWifiManager *self, gboolean is_hotspot_master);
void               phosh_wifi_manager_connect_network (PhoshWifiManager *self,
                                                       PhoshWifiNetwork *network);
void               phosh_wifi_manager_request_scan (PhoshWifiManager *self);
gboolean           phosh_wifi_manager_get_scanning (PhoshWifiManager *self);
NMActiveConnectionState phosh_wifi_manager_get_state (PhoshWifiManager *self);
NMActiveConnection     *phosh_wifi_manager_get_active_connection (PhoshWifiManager *self);

G_END_DECLS
