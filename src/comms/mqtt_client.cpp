/*
   -------------------------------------------------------------------
   EmonESP Serial to Emoncms gateway
   -------------------------------------------------------------------
   Adaptation of Chris Howells OpenEVSE ESP Wifi
   by Trystan Lea, Glyn Hudson, OpenEnergyMonitor

   Modified to use with the CircuitSetup.us Split Phase Energy Meter by jdeglavina
   Modified to use with EMS Workshop by dmendonca
   Modified to use with draft openami over mqtt by galgie - flexible topic and subtopic reporting of 
        front-of-the-meter StreetPoleEMS and behind-the-meter MDU Building multiEV charge/discharge subpanels
        mediate the resal time energy transfer functions of generate, store, consume, transform, transport actionable edge telemetry for use by both 
        introduced the concept of a distributed LeadEMS  and LVfeeder Lead EMS policy decision serving node
        located within the village, implemented as a Linux Java aggregation node planned for every 50-100 streetpoleEMS and may reside adjacent to a legacy STS/DLMS DCU node. 

   All adaptation GNU General Public License as below.

   -------------------------------------------------------------------

   This file is part of OpenEnergyMonitor.org project.  
   It was further extended by NESL.energy for additional front and behind the meter Sunspec Model report format introducing OPENAMI energy reporting 
   EmonESP is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 3, or (at your option)
   any later version.
   EmonESP is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
   GNU General Public License for more details.
   You should have received a copy of the GNU General Public License
   along with EmonESP; see the file COPYING.  If not, write to the
   Free Software Foundation, Inc., 59 Temple Place - Suite 330,
   Boston, MA 02111-1307, USA.

Behind the meter Use cases:
    MDU BUILDINg MULTI TENANT BUSS main a LeadEMSs at the MAINs publishes MAINs and balanced energy subsystems to Wan cloud and to Building Lan as mqtt energy status source of truth. 
    other building subsystem EMS subpanels such as HVAC and MultiEV and/or GismoPower stalls or building kitchen appliance subpanels keep each of  their subsystems in profile of Group Lead EMS distributing energy asset transfer policy
    schedules to the various building enrgy subsystems.     
The subsystems EMSs publish to the LeadEMS and optionally to each other on a well known mqtt discovery and negotiation channel
    UPnP like  discovery of Building edges check-in with the designated MAINs LeadEMS to receive each of their policy schedule bulk and periodically iterated updates
    The Lead EMS is a dual ESP32S3 running mostly in hotstandby reporting and remote configurable on an 2 way mqtt OPENAMI to the Utiity cloud edge and i=on a transient as needed can dro sync and allow the standby ESP32 to host a web browser that
    shows energy utlitizations stats and can accepte authenticated local command UX , THe behind the meter architecture is designed as a no single point of failure.  a n:1 EMS sparing strategy is possible in the 
Front of the Meter Use Case
   IEEE ISV StreetPoleEMS multi tenant bidirectional energy asset transfer Policy Enforcer Edge at the Smartened Village StreetPole. S\Each StreetPoleENS communicates with distributed GroupLead EMS policy serving Java Linux Nodes.
   Thes lead Java Linux nodes receive periodic usage telemetry from l\discoverred StreetPoleEMS edges and from front of meter and behind the meter DERs
   that periodically advertise their capabilities and name plate and present utilized capacities - key dimensions of DERs capabilities are  geneerate, transform, store and consume. 
   THe multiple streetpoleems edges  on a shared LVfeeder also has a single (and backup) declared "LVfeeder Lead EMS" that keeps a totalizer data maodel source of truth of the LVfeeder 
   energy transport nameplate capacity and present capacity sharing this over mqtt on a well known  published/discovered mqtt too the GroupLead policcy serving EMS ( Java Linix multicore node. 
   The Java Linux multicore GroupLead EMS policy serving nodes are independant decision makers for one or more designated or learned LVFeeders that it serves the generate, store, transform, and consume time-of-day policies to 

TODO - soon is to breakup this mqtt client as its taking on mqtt higher level separated roles for a designated LVFeeder LeadEMS vs a regular policy enforcing building
   or streetpoleEMS edge of a building energy subsystem specifc policy enforcer or streetpoleEMS LVfeeder EMS policy enforcer role at multitenant subpanel
TODO - MUST SOLVE: production deployment is not a single fixed MQTT_SERVER (see config.h). Each LV feeder needs its
   own filtering, EMS+DER-aware MQTT relay proxy/broker (primary + secondary for no-single-point-of-failure), local
   to the feeder, that locally brokers StreetPoleEMS/LeadEMS/tenant subpanel pub/sub and selectively relays
   filtered/aggregated topics upstream to the Java Linux GroupLead EMS policy node. This client currently only
   supports one hardcoded broker address/credential pair — connect/reconnect logic here will need to grow
   primary/secondary broker failover once the feeder-level relay proxy exists.
TODO perhaps can decouple the higher level topics telemetry formating of the key "openami" schema framework separate from the basic emchanical operation of
establishing and encode and decode json documents and mqtt operations of a 2way mqtt monitor and control plane framework. key openami subtopics
   o  EMS-3phase energy reports actionable telemetry
   o  EMS-harmonics energy actionable telemetry
   o  EMS- leakage energy actioanable telemetry
   o  per tenant meter single phase energy reports with localized leakage actionable telemetry
   o  EMS meaningful stats - actionable OAM learning  telemetry
   o  Tenant per meter stats - for example time stats in active operational edge DER  roles of generate, store, consume, transform
   add ability to add or remove openami subtopics based on the subpanel SKU and onbaord addressable 
   edge sensors (meters, leakage RCM) and actuators (normally closed and normally open designated contactors).
   
   IN a energy equity village and villager  empowerment business model its important to keep a lean well defined 2way mqtt measure and comman and control
   "potential" operations of the edge tenant or streetpole site edge ability to perform in all 4 or 5 modes of addressable 
   session oriented energy asset transfer policy measureable and enforceable energy categories of:
   o consume
   o generate
   o store
   o transform
   o transport

   Ideally each meter should have stats published of its powerflow managed energy asset transfer individual sessions performing as a 
   generate(export), store, consume(import), transform (AC-DC voltage coupled form, voltage level conversion),  transport (as a LVFeeder Lead EMS operational role) managed energy servcice entities  
Summary of New Stats          Counter	Description
mqtt_BWPubOut_payload_bytes
mqtt_BWPubOut_tcpip_bytes
mqtt_publish_count          outbound mqtt published report counts
mqtt_cmd_count++	          Counts total mqtt commands received inbound
mqtt_BWCmdIn_payload_bytes	Sum of all received inbound payload sizes
mqtt_BWCmdIn_tcpip_bytes	  Payload size + 60 bytes per cmd message received inbound
last_bandwidth_report_time  time in secs since last report



   */

#ifdef ENABLE_MQTT
#include "comms/mqtt_client.h"
#include <TimeLib.h>
#ifdef ENABLE_WIFI
  #include <WiFiMulti.h>
  #include <comms/wifi.h>
#endif
#ifdef ENABLE_ETHERNET
  #include <Ethernet.h>
  #include <comms/ethernet.h>
#endif
#include <core/data_model.h>
#include <core/config.h>
#include <core/service_mode.h>
#include <core/diagnostic_manager.h>
#include <ArduinoJson.h>
#ifdef ENABLE_MODBUS_MASTER
  #include <metering/modbus_master.h>
#endif
#ifdef METER_TYPE_ATM90E32
  #include <metering/meter_atm90e32.h>
  #include <metering/atm90e32_calibration.h>  // atm90e32_active_board_count()
#endif
#include <metering/sunspec_model_213.h>            // TODO breaks up into base and harmonics separated subtopics for openami
#include <metering/sunspec_model_213_base.h>       // stays true to Sunspec base 213 data model schema
#include <metering/sunspec_model_213_harmonics.h>  // TODO confirm if there is a harmonics report for Sunspec model and adapt or change to be flexible
#include <metering/leakage_model_ivy41a.h>         // these are actioanable leakage sensor measurements based on Type B leakage
#include <metering/sunspec_model_1.h>
#ifdef ENABLE_RELAYS
  #include <hw/i2c_ssr_bank.h>
  #include <hw/env_automation.h>
#endif
#include <metering/sunspec_model_11.h>
#include <metering/energy_accumulator.h>
#include <metering/ems_env_model.h>
#include <time_utils.h>
//#include "modbus_devices.h"             // added by Kevin - future use
#include "core/data_model.h"
// Debug MQTT serial output is controlled by the project-wide ENABLE_DEBUG flag.
// Do not add a separate ENABLE_DEBUG_MQTT define here.

#ifndef OPENAMI_FW_VERSION
#define OPENAMI_FW_VERSION "0.0"
#endif

// some mqtt banditch stats to include hourly/daily as its own publish
unsigned long mqtt_BWPubOut_payload_bytes = 0;
unsigned long mqtt_BWPubOut_tcpip_bytes = 0;
unsigned long mqtt_BWCmdIn_payload_bytes = 0;
unsigned long mqtt_BWCmdIn_tcpip_bytes = 0;
unsigned long mqtt_publish_count = 0; // outbound published report counts
unsigned long mqtt_cmd_count = 0;     // inbound  recived CMC request counts 
unsigned long last_bandwidth_report_time = 0;
//const unsigned long BANDWIDTH_REPORT_INTERVAL_MS = 3600000; // 1 hour report interval on mqtt bandwidth stats per subpanel
const unsigned long BANDWIDTH_REPORT_INTERVAL_MS = 300000; // debug only 5 min report interval on mqtt bandwidth stats per subpanel


#ifdef ENABLE_ETHERNET
  EthernetClient transportClient;
#else
  WiFiClient transportClient;
#endif
PubSubClient mqttclient(transportClient);

// TODO is to allow build time control bools here to enable openami schema subtopics to be included or not based on a subpanel model - TBD

unsigned long mqtt_interval_ts = 0;
static char mqtt_data[128] = "";
static int mqtt_connection_error_count = 0;
String topic_device;          // StreetPoleEMS globally unique device topic (publish/subscribe under here)
String topic_cmd;             // command topic (for 'southbound' commands)
String topic_dtm_lvfeeder_wildcard;

// Function prototype for mqtt_publish_json
void mqtt_publish_json(const char* subtopic, const JsonDocument* payload);
void mqtt_publish_retained_value(const char* subtopic, const char* payload);  // plain scalar (chartable)
void mqtt_publish_retained_value(const char* subtopic, const char* payload);
void mqtt_clear_retained_value(const char* subtopic);
void mqtt_publish_openami_status(const char* status);
void mqtt_publish_lvfeeder(bool connected, const char* feeder_id);

void generateTopics() {
  // Generate device topic: MQTT_TOPIC/device_id/
  topic_device.reserve(strlen(MQTT_TOPIC) + 1 + strlen(getDeviceID()) + 1 + 16);
  topic_device = MQTT_TOPIC;
  topic_device.concat("/");
  topic_device.concat(getDeviceID());
  topic_device.concat("/");

  // Generate command topic: MQTT_TOPIC/device_id/cmd
  topic_cmd = topic_device;
  topic_cmd.concat("cmd");

  topic_dtm_lvfeeder_wildcard = DTM_EMS_TOPIC_ROOT;
  topic_dtm_lvfeeder_wildcard.concat("/+/dtmami/lvfeeder");
}

// -------------------------------------------------------------------
// Broker TCP port. 8883 would be TLS, which is not implemented here.
#ifndef MQTT_PORT
#define MQTT_PORT 1883
#endif

// Decode PubSubClient's state() into something readable. Without this the logs
// print a bare integer and every connection failure looks identical.
static const char *mqtt_state_str(int state) {
  switch (state) {
    case -4: return "CONNECTION_TIMEOUT (broker did not respond in keepalive)";
    case -3: return "CONNECTION_LOST (network dropped)";
    case -2: return "CONNECT_FAILED (TCP connect refused/unreachable)";
    case -1: return "DISCONNECTED (clean client disconnect)";
    case  0: return "CONNECTED";
    case  1: return "BAD_PROTOCOL (broker rejected MQTT version)";
    case  2: return "BAD_CLIENT_ID (broker rejected device ID)";
    case  3: return "UNAVAILABLE (broker up but refusing connections)";
    case  4: return "BAD_CREDENTIALS (MQTT_USER/MQTT_PW rejected)";
    case  5: return "UNAUTHORIZED (client not permitted)";
    default: return "UNKNOWN";
  }
}

// MQTT Connect
// Called only when MQTT server field is populated
// -------------------------------------------------------------------
boolean mqtt_connect()
{
  // Raise the socket timeout before connecting: the Ethernet/WiFi client
  // defaults to 1000 ms, which is too tight for a DNS lookup plus TCP
  // handshake to a WAN broker such as shiftr.io. From modbus-testing.
  transportClient.setTimeout(5000);
  Serial.printf("MQTT: connecting to %s:%d as '%s' (socket timeout %d)\r\n",
                MQTT_SERVER, MQTT_PORT, getDeviceID(), transportClient.getTimeout());
  // todo ENABLE_DEBUG_MQTT=1;  // allow for 1883 or 8883 encrypted telemetry and command and control
  if (transportClient.connect(MQTT_SERVER, MQTT_PORT) != 1) //8883 for TLS
  {
     // This is the TCP layer, before any MQTT is spoken: DNS failure, no route,
     // firewall, or nothing listening on the port.
     Serial.printf("MQTT: TCP connect to %s:%d FAILED (DNS, routing, or broker down)\r\n",
                   MQTT_SERVER, MQTT_PORT);
     // todo ENABLE_DEBUG_MQTT=0;
     return (0);
  }

  mqttclient.setSocketTimeout(6);//MQTT_TIMEOUT);
  if (!mqttclient.setBufferSize(MAX_DATA_LEN + 200)) {
    Serial.printf("MQTT: failed to resize buffer to %u bytes\n", (unsigned)(MAX_DATA_LEN + 200));
  }
  mqttclient.setKeepAlive(180);

  char statusTopic[256];
  int status_topic_len = snprintf(statusTopic, sizeof(statusTopic), "%sstatus", topic_device.c_str());
  if (status_topic_len < 0 || status_topic_len >= (int)sizeof(statusTopic)) {
    Serial.println("MQTT: status topic buffer overflow");
    return false;
  }

  const char* disconnectedPayload = "{\"schema\":\"status_v1\",\"status\":\"disconnected\",\"ts\":0,\"fw\":\"" OPENAMI_FW_VERSION "\",\"ems_status\":\"unknown\",\"uptime_s\":0,\"ems_config\":0,\"ems_error\":0,\"ems_temp\":0,\"ems_tamper\":0,\"mqtt_connected\":false}";
  if (strcmp(MQTT_USER, "") == 0) {
    //allows for anonymous connection
    mqttclient.connect(getDeviceID(), statusTopic, 0, true, disconnectedPayload); // Attempt to connect
  } else {
    mqttclient.connect(getDeviceID(), MQTT_USER, MQTT_PW, statusTopic, 0, true, disconnectedPayload); // Attempt to connect
  }

  if (mqttclient.state() == 0) {
    Serial.printf("MQTT: connected to %s:%d\r\n", MQTT_SERVER, MQTT_PORT);
    
    //subscribe to command topic
    if (!mqttclient.subscribe(topic_cmd.c_str())) {
      delay(250);
      if (!mqttclient.subscribe(topic_cmd.c_str())) {
        delay(500);
        if (!mqttclient.subscribe(topic_cmd.c_str())) {
          Serial.printf("MQTT: FAILED TO SUBSCRIBE TO COMMAND TOPIC: %s\r\n", topic_cmd.c_str());
          return false;
        }
      }
    }
    Serial.printf("MQTT: SUBSCRIBED TO COMMAND TOPIC: %s\r\n", topic_cmd.c_str());

    if (!mqttclient.subscribe(topic_dtm_lvfeeder_wildcard.c_str())) {
      Serial.printf("MQTT: FAILED TO SUBSCRIBE TO DTM LVFEEDER TOPIC: %s\r\n", topic_dtm_lvfeeder_wildcard.c_str());
    } else {
      Serial.printf("MQTT: SUBSCRIBED TO DTM LVFEEDER TOPIC: %s\r\n", topic_dtm_lvfeeder_wildcard.c_str());
    }
    mqtt_publish_lvfeeder(false, ems_env_cache.feeder_id);

    mqtt_clear_retained_value("status/status");
    mqtt_publish_openami_status("connected");
  } else {
    const int st = mqttclient.state();
    Serial.printf("MQTT: broker %s:%d REJECTED connection - state %d: %s\r\n",
                  MQTT_SERVER, MQTT_PORT, st, mqtt_state_str(st));
    return (0);
  }
  return (1);
}

/**
 * Publish a SunSpec Model 213 (3-phase AC meter) report aggregated from all
 * available CT channels.
 *
 * Channel-to-phase mapping (IC1: channels 0-2, IC2: channels 3-5):
 *   ch 0, 3 → Phase A
 *   ch 1, 4 → Phase B
 *   ch 2, 5 → Phase C
 *
 * Current, active power, reactive power, apparent power, and energy are summed
 * per phase.  Voltage is taken from the first channel assigned to each phase
 * (IC1 channel for that phase).  Power factor per phase is derived from
 * active / apparent power (guarded against division by zero).
 *
 * Accepts up to 6 channels; extra channels beyond 6 are ignored.
 */
void mqtt_publish_EMS_3Ph(const PowerData readings[], int count) {
  // Channel-to-phase index: 0=A, 1=B, 2=C (IC1 ch 0/1/2 and IC2 ch 3/4/5
  // map to the same three phases, so two CT channels contribute per phase).
  static const int CHANNEL_TO_PHASE[6] = {0, 1, 2, 0, 1, 2};

  float voltage[3]        = {0.0f};
  float current[3]        = {0.0f};
  float active_power[3]   = {0.0f};
  float reactive_power[3] = {0.0f};
  float apparent_power[3] = {0.0f};
  float import_energy[3]  = {0.0f};
  float export_energy[3]  = {0.0f};
  bool  volt_set[3]       = {false, false, false};
  float frequency         = 0.0f;
  long  timestamp         = 0;

  int effective = (count < 6) ? count : 6;
  for (int ch = 0; ch < effective; ch++) {
    int ph = CHANNEL_TO_PHASE[ch];
    // Use the first (IC1) channel's voltage and frequency for each phase.
    if (!volt_set[ph]) {
      voltage[ph] = readings[ch].voltage;
      volt_set[ph] = true;
    }
    if (frequency == 0.0f) frequency = readings[ch].frequency;
    if (timestamp == 0)    timestamp  = (long)readings[ch].timestamp_last_report;
    current[ph]        += readings[ch].current;
    active_power[ph]   += readings[ch].active_power;
    reactive_power[ph] += readings[ch].reactive_power;
    apparent_power[ph] += readings[ch].apparent_power;
    import_energy[ph]  += readings[ch].import_energy;
    export_energy[ph]  += readings[ch].export_energy;
  }

  SunSpecModel213 sunSpecData;
  // Phase A
  sunSpecData.PhVphA  = voltage[0];
  sunSpecData.AphA    = current[0];
  sunSpecData.WphA    = active_power[0]   * 1000.0f;
  sunSpecData.VarphA  = reactive_power[0] * 1000.0f;
  sunSpecData.VAphA   = apparent_power[0] * 1000.0f;
  sunSpecData.PFphA   = (apparent_power[0] > 0.0f)
                          ? active_power[0] / apparent_power[0] : 0.0f;
  sunSpecData.TotWhAImport = import_energy[0] * 1000.0f;
  sunSpecData.TotWhAExport = export_energy[0] * 1000.0f;
  // Phase B
  sunSpecData.PhVphB  = voltage[1];
  sunSpecData.AphB    = current[1];
  sunSpecData.WphB    = active_power[1]   * 1000.0f;
  sunSpecData.VarphB  = reactive_power[1] * 1000.0f;
  sunSpecData.VAphB   = apparent_power[1] * 1000.0f;
  sunSpecData.PFphB   = (apparent_power[1] > 0.0f)
                          ? active_power[1] / apparent_power[1] : 0.0f;
  sunSpecData.TotWhBImport = import_energy[1] * 1000.0f;
  sunSpecData.TotWhBExport = export_energy[1] * 1000.0f;
  // Phase C
  sunSpecData.PhVphC  = voltage[2];
  sunSpecData.AphC    = current[2];
  sunSpecData.WphC    = active_power[2]   * 1000.0f;
  sunSpecData.VarphC  = reactive_power[2] * 1000.0f;
  sunSpecData.VAphC   = apparent_power[2] * 1000.0f;
  sunSpecData.PFphC   = (apparent_power[2] > 0.0f)
                          ? active_power[2] / apparent_power[2] : 0.0f;
  sunSpecData.TotWhCImport = import_energy[2] * 1000.0f;
  sunSpecData.TotWhCExport = export_energy[2] * 1000.0f;
  // Totals across all phases (Wh)
  sunSpecData.TotWhImport = (import_energy[0] + import_energy[1] + import_energy[2]) * 1000.0f;
  sunSpecData.TotWhExport = (export_energy[0] + export_energy[1] + export_energy[2]) * 1000.0f;
  sunSpecData.Hz = frequency;

  JsonDocument jsonDoc;
  sunSpecData.toJson(jsonDoc);
  jsonDoc["timestamp"] = timestamp;

  mqtt_publish_json("subpanel_3Ph", &jsonDoc);
}

// Default wiring: 1 phase per CircuitSetup 6-channel board, not 1 phase per
// channel - board 0 -> phase A (black), board 1 -> phase B (red), board 2 ->
// phase C (blue) (see readings[].phase, set in meter_atm90e32.cpp). phaseIndex
// is 0/1/2; out-of-range falls back to "A_black" rather than indexing OOB.
static const char* phase_color_label(int phaseIndex) {
  switch (phaseIndex) {
    case 1: return "B_red";
    case 2: return "C_blue";
    default: return "A_black";
  }
}

void mqtt_publish_Meter(int meterId, const PowerData& meterData) {
  SunSpecModel11 sunSpecData;
  // publish Model 11  SUnspec schema here for per tenant single phase
  // For now assume phase A. This can be extended to put the meter readings in the
  // correct phase using configuration data about which meter is on which phase.
  //TODO grab the specific cached meterId  PowerData[i] for example
  const int phaseIndex = (meterData.phase >= 0) ? (meterData.phase % 3) : (meterId % 3);
  sunSpecData.PhV= meterData.voltage;
  sunSpecData.PhA = meterData.current;
  sunSpecData.PhW = meterData.active_power * 1000;
  sunSpecData.TotWhImport = meterData.import_energy * 1000;
  sunSpecData.TotWhExport = meterData.export_energy * 1000;
  // TotAh/TotVarhImport-Export (lifetime) and Tot15mWh/TotHrWh/TotDayWh
  // (current rolling window) - software-accumulated, see energy_accumulator.h.
  // RAM-only: all reset to 0 on reboot, unlike TotWhImport/Export above
  // which come from the ATM90E32's own energy registers.
  const ChannelEnergyAccum& energyAccum = get_channel_energy_accum(meterId);
  sunSpecData.TotAh = energyAccum.ah;
  sunSpecData.TotVarhImport = energyAccum.varh_import;
  sunSpecData.TotVarhExport = energyAccum.varh_export;
  sunSpecData.Tot15mWhImport = energyAccum.wh_15m_import;
  sunSpecData.Tot15mWhExport = energyAccum.wh_15m_export;
  sunSpecData.TotHrWhImport = energyAccum.wh_hr_import;
  sunSpecData.TotHrWhExport = energyAccum.wh_hr_export;
  sunSpecData.TotDayWhImport = energyAccum.wh_day_import;
  sunSpecData.TotDayWhExport = energyAccum.wh_day_export;
  sunSpecData.Hz = meterData.frequency;
  sunSpecData.PF  = meterData.power_factor;
  // Assign apparent and reactive power to their correct SunSpec fields.
  // See data_model.h unit convention: fields stored in kVA/kVAr, * 1000 → VA/VAr.
  sunSpecData.VA  = meterData.apparent_power  * 1000;
  sunSpecData.Var = meterData.reactive_power  * 1000;
// TODO add actioanable locally interpreted metadata to the report 

  long timestamp = meterData.timestamp_last_report;
  // Use stack buffer to avoid String heap allocation (consistent with mqtt_publish_json).
  char topicBuf[16];
  snprintf(topicBuf, sizeof(topicBuf), "meter_%d", meterId);

  JsonDocument jsonDoc;
  jsonDoc["timestamp"] = timestamp;
  jsonDoc["meter_id"] = meterId;
  // Pre-seed model_id/length in the same order toJson() below writes them -
  // ArduinoJson updates an existing key's value in place without moving its
  // position, so toJson()'s own doc["model_id"]/doc["length"] assignments
  // are harmless no-op rewrites here, and this lets Phase land right after
  // length on the wire (19 Dec 2026 ask) without duplicating it inside the
  // shared SunSpecModel11::toJson().
  jsonDoc["model_id"] = sunSpecData.model_id;
  jsonDoc["length"] = sunSpecData.length;
  jsonDoc["Phase"] = phaseIndex + 1;
  jsonDoc["phase_label"] = phase_color_label(phaseIndex);
  // Totals, then details, then SSR items - sunSpecData.toJson() writes totals
  // (TotWhImport..TotDayWhExport) before details (Hz/PhA/PhV/PhW/VA/Var/PF),
  // so calling it here (ahead of the SSR block below) gives the whole
  // meter_x payload that same totals -> details -> SSR item order on the wire.
  sunSpecData.toJson(jsonDoc);
#ifdef ENABLE_RELAYS
  const RelayRule relayRule = get_relay_rule((uint8_t)meterId);
  const bool relayMapped = (meterId >= 0 && meterId < get_i2c_ssr_channel_count());
  const uint8_t relayId = relayMapped ? (uint8_t)meterId : 0;
  const bool kwhExceeded = relayMapped && relayRule.kwh_limit >= 0.0f && meterData.total_energy > relayRule.kwh_limit;
  const bool kwExceeded = relayMapped && relayRule.kw_limit >= 0.0f && meterData.active_power > relayRule.kw_limit;
  jsonDoc["ssr_present"] = relayMapped;
  jsonDoc["ssr_relay_id"] = relayMapped ? meterId : -1;
  jsonDoc["ssr_board"] = relayMapped ? (relayId / I2C_SSR_CHANNELS_PER_BOARD) : -1;
  jsonDoc["ssr_channel"] = relayMapped ? (relayId % I2C_SSR_CHANNELS_PER_BOARD) : -1;
  jsonDoc["ssr_role"] = relayMapped ? relay_role_name(relayId) : "none";
  jsonDoc["ssr_closed"] = relayMapped ? get_i2c_ssr_channel_closed(relayId) : false;
  jsonDoc["ssr_state"] = (relayMapped && get_i2c_ssr_channel_closed(relayId)) ? "closed" : "open";
  jsonDoc["tenant_service_class"] = tenant_service_class_name(relayRule.service_class);
  jsonDoc["warning_alert_given"] = relayRule.warning_alert_given;
  jsonDoc["warning_active"] = relayRule.warning_alert_given && !relayRule.tripped;
  jsonDoc["relay_tripped"] = relayRule.tripped;
  jsonDoc["threshold_exceeded"] = kwhExceeded || kwExceeded;
  jsonDoc["kwh_threshold_exceeded"] = kwhExceeded;
  jsonDoc["kw_threshold_exceeded"] = kwExceeded;
  jsonDoc["kwh_limit"] = relayRule.kwh_limit;
  jsonDoc["kw_limit"] = relayRule.kw_limit;
  jsonDoc["warning_grace_ms"] = relayRule.warning_grace_ms > 0 ? relayRule.warning_grace_ms : (uint32_t)RelayDefault_warning_grace_ms;
  jsonDoc["excess_trip_ms"] = relayRule.excess_trip_ms > 0 ? relayRule.excess_trip_ms : (uint32_t)RelayDefault_excess_trip_ms;
  jsonDoc["exceeded_since_ms"] = relayRule.exceeded_since_ms;
  jsonDoc["warning_since_ms"] = relayRule.warning_since_ms;
#else
  jsonDoc["ssr_present"] = false;
  jsonDoc["ssr_relay_id"] = -1;
  jsonDoc["ssr_board"] = -1;
  jsonDoc["ssr_channel"] = -1;
  jsonDoc["ssr_role"] = "disabled";
  jsonDoc["ssr_closed"] = false;
  jsonDoc["ssr_state"] = "disabled";
  jsonDoc["tenant_service_class"] = "normal";
  jsonDoc["warning_alert_given"] = false;
  jsonDoc["warning_active"] = false;
  jsonDoc["relay_tripped"] = false;
  jsonDoc["threshold_exceeded"] = false;
  jsonDoc["kwh_threshold_exceeded"] = false;
  jsonDoc["kw_threshold_exceeded"] = false;
  jsonDoc["kwh_limit"] = -1.0f;
  jsonDoc["kw_limit"] = -1.0f;
  jsonDoc["warning_grace_ms"] = RelayDefault_warning_grace_ms;
  jsonDoc["excess_trip_ms"] = RelayDefault_excess_trip_ms;
  jsonDoc["exceeded_since_ms"] = 0;
  jsonDoc["warning_since_ms"] = 0;
#endif

  mqtt_publish_json(topicBuf, &jsonDoc);
}

void mqtt_publish_openami_status(const char* status) {
  JsonDocument jsonDoc;
  const bool isConnectedStatus = (strcmp(status, "connected") == 0) && mqttclient.connected();
  jsonDoc["schema"] = "status_v1";
  jsonDoc["ts"] = now();
  jsonDoc["fw"] = OPENAMI_FW_VERSION;
  jsonDoc["ems_status"] = service_mode_name(service_mode_current());
  jsonDoc["uptime_s"] = millis() / 1000UL;
  jsonDoc["ems_config"] = 0;
  jsonDoc["ems_error"] = 0;
#ifdef ENABLE_MODBUS_MASTER
  jsonDoc["ems_temp"] = (get_sht20_success_count() > 0) ? get_sht20_temperature() : 0;
#else
  jsonDoc["ems_temp"] = 0;
#endif
  jsonDoc["ems_tamper"] = 0;
  jsonDoc["mqtt_connected"] = isConnectedStatus;
  jsonDoc["device_id"] = getDeviceID();
  jsonDoc["topic_root"] = MQTT_TOPIC;
  jsonDoc["broker"] = MQTT_SERVER;
  jsonDoc["status_ms"] = millis();
  jsonDoc["publish_count"] = mqtt_publish_count;
  jsonDoc["cmd_count"] = mqtt_cmd_count;
#ifdef ENABLE_WIFI
  jsonDoc["wifi"] = wifi_client_connected() ? "up" : "down";
  jsonDoc["wifi_up"] = wifi_client_connected();
  jsonDoc["wifi_ip"] = wifi_client_connected() ? get_wifi_ip() : "";
  // Adjacent to wifi_ip, same as subpanel_ENV's wifi_ssid (mqtt_publish_EMS_ENV()
  // below) - the two travel together for diagnosing "connected to the wrong AP"
  // in the field. This topic (status) didn't carry it before this pass.
  jsonDoc["wifi_ssid"] = wifi_client_connected() ? get_wifi_ssid() : "";
#else
  jsonDoc["wifi"] = "down";
  jsonDoc["wifi_up"] = false;
  jsonDoc["wifi_ip"] = "";
  jsonDoc["wifi_ssid"] = "";
#endif
#ifdef ENABLE_ETHERNET
  jsonDoc["eth"] = ethernet_connected() ? "up" : "down";
  jsonDoc["eth_up"] = ethernet_connected();
  jsonDoc["eth_ip"] = ethernet_connected() ? get_eth_ip() : "";
#else
  jsonDoc["eth"] = "down";
  jsonDoc["eth_up"] = false;
  jsonDoc["eth_ip"] = "";
#endif
  mqtt_publish_json("status", &jsonDoc);
  mqtt_publish_retained_value("state_mqtt", status);
}

// Publish SunSpec Model 1 manufacturer/nameplate data for this subpanel.
void mqtt_publish_EMS_MFR(long timestamp) {
  SunSpecModel1_EMS MFRData;
  JsonDocument jsonDoc;
  MFRData.toJson(jsonDoc);
  jsonDoc["timestamp"] = timestamp;
  mqtt_publish_json("subpanel_MFR", &jsonDoc);
}

// Publish subpanel environmental data — temperature and humidity from the SHT20
// sensor (always present on the RS-485 bus).
void mqtt_publish_EMS_ENV(long timestamp) {
  (void)timestamp;
  // Only populate sensor values once the SHT20 has returned at least one
  // successful poll response — avoids publishing 0°C / 0% as real data
  // during boot or when the sensor is absent.
  JsonDocument jsonDoc;
  ems_env_cache.toJson(jsonDoc);
  jsonDoc["timestamp"] = ems_env_cache.last_seen_at;
  jsonDoc["time_sync_valid"] = utc_time_is_valid();
  jsonDoc["status_ms"] = millis();
  jsonDoc["meter_count"] = MODBUS_NUM_METERS;
  jsonDoc["ct0_amps"] = (MODBUS_NUM_METERS > 0) ? readings[0].current : 0.0f;
  jsonDoc["ct1_amps"] = (MODBUS_NUM_METERS > 1) ? readings[1].current : 0.0f;
  jsonDoc["r0_current"] = (MODBUS_NUM_METERS > 0) ? readings[0].current : 0.0f;
#ifdef METER_TYPE_ATM90E32
  jsonDoc["cs_ok_0"] = atm90e32_board_ok(0);
  // atm90e32_board_ok() already returns false for a board index >=
  // atm90e32_active_board_count(), so no separate bounds check is needed
  // here now that the board count is a runtime setting.
  jsonDoc["cs_ok_1"] = atm90e32_board_ok(1);
#else
  jsonDoc["cs_ok_0"] = false;
  jsonDoc["cs_ok_1"] = false;
#endif
#ifdef ENABLE_WIFI
  jsonDoc["wifi"] = wifi_client_connected() ? "up" : "down";
  jsonDoc["wifi_up"] = wifi_client_connected();
  jsonDoc["wifi_ip"] = wifi_client_connected() ? get_wifi_ip() : "";
  // The SSID actually associated to - may be WIFI_SSID_2/_3/_4 rather than
  // the primary WIFI_SSID slot, since setup_wifi()'s scan-and-select step
  // (src/comms/wifi.cpp) connects to whichever configured network has the
  // strongest signal, not always the first-preference one.
  jsonDoc["wifi_ssid"] = wifi_client_connected() ? get_wifi_ssid() : "";
#else
  jsonDoc["wifi"] = "down";
  jsonDoc["wifi_up"] = false;
  jsonDoc["wifi_ip"] = "";
  jsonDoc["wifi_ssid"] = "";
#endif
  jsonDoc["ble"] = "down";
  jsonDoc["ble_up"] = false;
#ifdef ENABLE_RELAYS
  // Cold/heat/humidity SSR automation state - driven by this same SHT20
  // reading (env_automation.h), surfaced here rather than a separate topic
  // since it's just another view of the temp/humidity data already above.
  {
    const EnvAutomationRule envRule = get_env_automation_rule();
    jsonDoc["cold_trigger_c"] = envRule.cold_trigger_c;
    jsonDoc["cold_relay"] = envRule.cold_relay;
    jsonDoc["cold_active"] = envRule.cold_active;
    jsonDoc["heat_trigger_c"] = envRule.heat_trigger_c;
    jsonDoc["heat_relay"] = envRule.heat_relay;
    jsonDoc["heat_active"] = envRule.heat_active;
    jsonDoc["humid_trigger_pct"] = envRule.humid_trigger_pct;
    jsonDoc["humid_relay"] = envRule.humid_relay;
    jsonDoc["humid_active"] = envRule.humid_active;
  }
#endif
#ifdef ENABLE_ETHERNET
  jsonDoc["eth"] = ethernet_connected() ? "up" : "down";
  jsonDoc["eth_up"] = ethernet_connected();
  jsonDoc["eth_ip"] = ethernet_connected() ? get_eth_ip() : "";
#else
  jsonDoc["eth"] = "down";
  jsonDoc["eth_up"] = false;
  jsonDoc["eth_ip"] = "";
#endif
  mqtt_publish_json("subpanel_ENV", &jsonDoc);
}

void mqtt_publish_CircuitSetup(long timestamp) {
  JsonDocument jsonDoc;
  jsonDoc["timestamp"] = timestamp;
  jsonDoc["meter_count"] = MODBUS_NUM_METERS;
#ifdef METER_TYPE_ATM90E32
  jsonDoc["meter_SOC"] = "ATM90E32";
  // Runtime-commissioned count (data/config.json's "active_boards"), not
  // the ATM90E32_MAX_BOARDS hardware ceiling - see
  // atm90e32_active_board_count()'s doc comment (atm90e32_calibration.h).
  jsonDoc["board_count"] = atm90e32_active_board_count();
  JsonArray boards = jsonDoc["board_ok"].to<JsonArray>();
  for (int board = 0; board < atm90e32_active_board_count(); board++) {
    boards.add(atm90e32_board_ok(board));
  }
  // Gain-write health, reset every boot (see meter_atm90e32.cpp's
  // setup_atm90e32() and the counters' own doc comment there) - not a
  // rolling lifetime total, so a 0 here only means "fine since the last
  // reboot", not "never happened". gain_write_attempt_failures counts every
  // individual failed write attempt (even ones a retry recovered from);
  // gain_write_final_failures counts ICs that exhausted every retry and are
  // actually running on the wrong voltage/current gain right now.
  jsonDoc["gain_write_attempt_failures"] = atm90e32_stats_gain_write_attempt_failures();
  jsonDoc["gain_write_final_failures"] = atm90e32_stats_gain_write_final_failures();
  // Separate from the two above: a gain register reverting well AFTER a
  // clean boot, caught by poll_atm90e32()'s periodic runtime check rather
  // than anything in the one-time boot sequence. See meter_atm90e32.cpp's
  // check_and_repair_runtime_gain() doc comment.
  jsonDoc["gain_runtime_drift_repairs"] = atm90e32_stats_gain_runtime_drift_repairs();
  // Per-IC health, merged in here (was a separate subpanel_atm90e32_diag
  // subtopic, 18 Dec 2026 - folded into this one since both are
  // "CircuitSetup/ATM90E32 commissioning health" at different granularity,
  // board_ok[] above vs. per-IC below, and didn't need two topics). A
  // "suspect metering IC/blade" (meter_atm90e32.cpp's ic_suspect[] - an IC
  // that failed 2 full rounds of 3 begin() attempts, at boot or at runtime,
  // see begin_with_gain_retry_rounds()'s doc comment) is a more specific
  // signal than board_ok[] alone: a board can be "ok" (IC1 responding) while
  // its IC2 is suspect, which board_ok[] can't express. Board 1 (0-indexed)
  // IC2 on this deployment was the case this was built for, 18 Dec 2026 -
  // see project_atm90e32_cfgregaccen_bug.md.
  //
  // BACKLOG: fold into a future dedicated alerts subtopic (dtmami/alerts in
  // the sibling DTM-EMS product, NESL-admin/dtm-ems branch
  // dtm-ems-atm90E36, include/energy/opendtm_model.h's
  // OpenDTMAlertState/OpenDTMEventTiming) once one exists here - a
  // "suspect_hw" alert would carry the same ic_suspect[] signal these
  // fields already have, just wrapped in that struct's
  // active/occurrence_count/active_since_ms/recommendation shape instead of
  // a flat per-IC array, and able to notify once-on-transition rather than
  // every publish cycle. Not built now because this codebase has no alerts
  // subtopic yet to extend - these fields are what that extension would
  // read from.
  jsonDoc["suspect_count"] = atm90e32_suspect_count();
  JsonArray ics = jsonDoc["ics"].to<JsonArray>();
  for (int board = 0; board < atm90e32_active_board_count(); board++) {
    for (int half = 0; half < 2; half++) {
      const int icIndex = board * 2 + half;
      JsonObject ic = ics.add<JsonObject>();
      ic["board"] = board;
      ic["ic"] = half + 1;  // 1=IC1, 2=IC2 - matches the ATM90E32_IC1/IC2 serial labels
      ic["cs_gpio"] = atm90e32_ic_cs_pin(icIndex);
      ic["ct_start"] = board * 6 + half * 3 + 1;
      ic["ct_end"] = board * 6 + half * 3 + 3;
      ic["suspect"] = atm90e32_ic_suspect(icIndex);
    }
  }
#else
  jsonDoc["meter_SOC"] = "Modbus";
  jsonDoc["board_count"] = 0;
#endif
  JsonArray meters = jsonDoc["meters"].to<JsonArray>();
  for (int meterId = 0; meterId < MODBUS_NUM_METERS; meterId++) {
    JsonObject meter = meters.add<JsonObject>();
    meter["meter_id"] = meterId;
    // 1 phase per 6-channel board (meterId / 6), not 1 phase per channel -
    // see phase_color_label()'s doc comment.
    const int boardPhaseIndex = (meterId / 6) % 3;
    meter["phase"] = boardPhaseIndex + 1;
    meter["phase_label"] = phase_color_label(boardPhaseIndex);
    meter["ct_channel"] = meterId;
  }
  mqtt_publish_json("subpanel_circuitsetup", &jsonDoc);
}

// Cross-subsystem "suspect hardware" alert (core/diagnostic_manager.h) -
// one entry per source_id that's reported an active failure, with
// occurrence_count/active_since so a chronic condition (e.g. one ATM90E32
// IC that has failed every gain-write retry since boot) reads as one
// ongoing event instead of a raw counter a human has to reverse-engineer.
// Published hourly, aligned to the top of the hour (see loop_mqtt()) - not
// on the same elapsed-ms-since-boot cadence as the other subpanel_* topics.
void mqtt_publish_HardwareDiag(long timestamp) {
  const int activeCount = diag_active_count();
  JsonDocument jsonDoc;
  jsonDoc["timestamp"] = timestamp;
  jsonDoc["active_count"] = activeCount;
  JsonArray sourcesArr = jsonDoc["sources"].to<JsonArray>();
  // Unconditional, not ENABLE_DEBUG-gated - same reasoning as
  // meter_atm90e32.cpp's own gain-write logging: a chronic suspect-hardware
  // condition is operational health, not a debug-only detail, and this is
  // the one-per-hour summary that should never be silent.
  Serial.printf("DIAG: hourly hardware diagnostic report - %d active source(s)\n", activeCount);
  for (int i = 0; i < DIAG_MAX_SOURCES; i++) {
    const DiagSource* src = diag_get_source(i);
    if (src == nullptr) continue;
    JsonObject s = sourcesArr.add<JsonObject>();
    s["source_id"] = src->source_id;
    s["active"] = src->active;
    s["occurrence_count"] = src->occurrence_count;
    s["active_since"] = src->active_since_epoch;
    s["last_report"] = src->last_report_epoch;
    s["code"] = src->last_code;
    s["recommendation"] = src->recommendation;
    if (src->active) {
      Serial.printf("DIAG:   ACTIVE source=%s code=%s occurrences=%lu active_since_epoch=%lu - %s\n",
                    src->source_id, src->last_code, (unsigned long)src->occurrence_count,
                    (unsigned long)src->active_since_epoch, src->recommendation);
    }
  }
  mqtt_publish_json("subpanel_diag", &jsonDoc);
}

void mqtt_publish_SSR(long timestamp) {
  JsonDocument jsonDoc;
  jsonDoc["timestamp"] = timestamp;
#ifdef ENABLE_RELAYS
  jsonDoc["board_count"] = I2C_SSR_BOARD_COUNT;
  jsonDoc["channels_per_board"] = I2C_SSR_CHANNELS_PER_BOARD;
  jsonDoc["channel_count"] = get_i2c_ssr_channel_count();
  jsonDoc["tenant_relay_count"] = SSR_TENANT_RELAY_COUNT;

  JsonArray boards = jsonDoc["boards"].to<JsonArray>();
  for (uint8_t boardId = 0; boardId < I2C_SSR_BOARD_COUNT; boardId++) {
    JsonObject board = boards.add<JsonObject>();
    board["board"] = boardId;
    board["ok"] = get_i2c_ssr_board_ok(boardId);
    board["channels"] = I2C_SSR_CHANNELS_PER_BOARD;
  }

  JsonArray relays = jsonDoc["relays"].to<JsonArray>();
  for (uint8_t relayId = 0; relayId < get_i2c_ssr_channel_count(); relayId++) {
    const RelayRule rule = get_relay_rule(relayId);
    const bool closed = get_i2c_ssr_channel_closed(relayId);
    const bool tenantRelay = relayId < SSR_TENANT_RELAY_COUNT;
    const int meterId = (tenantRelay && relayId < MODBUS_NUM_METERS) ? relayId : -1;
    bool kwhExceeded = false;
    bool kwExceeded = false;
#ifdef ENABLE_MODBUS_MASTER
    if (meterId >= 0) {
      kwhExceeded = rule.kwh_limit >= 0.0f && readings[meterId].total_energy > rule.kwh_limit;
      kwExceeded = rule.kw_limit >= 0.0f && readings[meterId].active_power > rule.kw_limit;
    }
#endif

    JsonObject relay = relays.add<JsonObject>();
    relay["relay_id"] = relayId;
    relay["board"] = relayId / I2C_SSR_CHANNELS_PER_BOARD;
    relay["channel"] = relayId % I2C_SSR_CHANNELS_PER_BOARD;
    relay["role"] = relay_role_name(relayId);
    relay["meter_id"] = meterId;
    relay["closed"] = closed;
    relay["state"] = closed ? "closed" : "open";
    relay["board_ok"] = get_i2c_ssr_board_ok(relayId / I2C_SSR_CHANNELS_PER_BOARD);
    relay["service_class"] = tenant_service_class_name(rule.service_class);
    relay["warning_alert_given"] = rule.warning_alert_given;
    relay["warning_active"] = rule.warning_alert_given && !rule.tripped;
    relay["tripped"] = rule.tripped;
    relay["threshold_exceeded"] = kwhExceeded || kwExceeded;
    relay["kwh_threshold_exceeded"] = kwhExceeded;
    relay["kw_threshold_exceeded"] = kwExceeded;
    relay["kwh_limit"] = rule.kwh_limit;
    relay["kw_limit"] = rule.kw_limit;
    relay["warning_grace_ms"] = rule.warning_grace_ms > 0 ? rule.warning_grace_ms : (uint32_t)RelayDefault_warning_grace_ms;
    relay["excess_trip_ms"] = rule.excess_trip_ms > 0 ? rule.excess_trip_ms : (uint32_t)RelayDefault_excess_trip_ms;
    relay["exceeded_since_ms"] = rule.exceeded_since_ms;
    relay["warning_since_ms"] = rule.warning_since_ms;
  }
#else
  jsonDoc["board_count"] = 0;
  jsonDoc["channels_per_board"] = 0;
  jsonDoc["channel_count"] = 0;
  jsonDoc["tenant_relay_count"] = 0;
#endif
  mqtt_publish_json("subpanel_ssr", &jsonDoc);
}

// Publish per-phase harmonic distortion report. TODO: wire real FFT or meter register data.
void mqtt_publish_Harmonics(long timestamp) {
  SunSpecModel213Harmonics harmonicsData;
  JsonDocument jsonDoc;
  harmonicsData.toJson(jsonDoc);
  jsonDoc["timestamp"] = timestamp;
  mqtt_publish_json("subpanel_harmonics", &jsonDoc);
}

void mqtt_publish_Leakage(String meterId, const PowerData& meterData) {
#if defined(ENABLE_MODBUS_MASTER) && defined(ENABLE_LEAKAGE_MD0630)
  // Live AC/DC residual current from the MD0630 (or the mock ramp when LEAKAGE_MOCK).
  const LeakageModel& leakageData = get_leakage_model();
#else
  LeakageModel leakageData;   // no leakage sensor configured — publishes defaults
#endif

  // TODO prepare actionable DC and AC leakage measurments, patterns and stats, and faults, and outages
  // TODO add adaptive publish rate as leakage grows from none to 
  // TODO see modbus register suite from IVY Metering RCD, RVD, differentiator for AC leakage is to include phase angle of leakage current vs phase 
  // leakage can be powerflow direction sensitive  and dependant
  long timestamp = meterData.timestamp_last_report;
  String topicBuf = "subpanel_RCMleaks"; //TODO + phaseId; and/OR + meterid;

  JsonDocument jsonDoc;
  leakageData.toJson(jsonDoc);
  jsonDoc["timestamp"] = timestamp;

  mqtt_publish_json(topicBuf.c_str(), &jsonDoc);
  // The standalone rcm_ac_mA/rcm_dc_mA plain-number retained topics (removed
  // 18 Dec 2026) were a separate publish for the exact same values already
  // in the JSON above (acSinusoidal.value_mA / dc.value_mA) - merged away
  // rather than kept as a duplicate. NOTE: this does trade away one real
  // capability - MQTT Explorer (and similar dashboards) only auto-charts a
  // topic whose payload is a single plain number, so acSinusoidal/dc's
  // value_mA now need a JSON-path-aware chart/dashboard to graph live,
  // where the old rcm_ac_mA/rcm_dc_mA topics worked out of the box.
}

/*
MQTT Stats
What We’ll Track and report hourly
  MQTT payload bytes (JSON body).
  Estimated TCP/IP overhead per publish (default assumption: ~60 bytes per publish).
  Packet count.


void mqtt_publish_BWPubOut_stats() {  // outgoing bandwidth used per streetpoleEMS stat
    JsonDocument statsDoc;
    statsDoc["interval_ms"] = BANDWIDTH_REPORT_INTERVAL_MS;
    statsDoc["pubout_count"] = mqtt_publish_count;
    statsDoc["payload_bytes"] = mqtt_BWPubOut_payload_bytes;
    statsDoc["tcpip_bytes"] = mqtt_BWPubOut_tcpip_bytes;
    statsDoc["timestamp"] = now();

    mqtt_publish_json("subpanel_BWPubOut", &statsDoc);

    // Reset counters
    mqtt_BWPubOut_payload_bytes = 0;
    mqtt_BWPubOut_tcpip_bytes = 0;
    mqtt_publish_count = 0;
}
*/

void mqtt_publish_BWPubOut_stats() {
    JsonDocument statsDoc;

    unsigned long current_time = millis();
    unsigned long elapsed_ms = current_time - last_bandwidth_report_time;
    float elapsed_sec = elapsed_ms / 1000.0;

    // Calculate average bits per second
    unsigned long total_bits_out = mqtt_BWPubOut_tcpip_bytes * 8;
    float avg_bps_out = (elapsed_sec > 0) ? total_bits_out / elapsed_sec : 0;

    statsDoc["interval_ms"] = BANDWIDTH_REPORT_INTERVAL_MS;
    statsDoc["pubout_count"] = mqtt_publish_count;
    statsDoc["payload_bytes"] = mqtt_BWPubOut_payload_bytes;
    statsDoc["tcpip_bytes"] = mqtt_BWPubOut_tcpip_bytes;
    statsDoc["avg_bps_out"] = (int)avg_bps_out;
    statsDoc["timestamp"] = now();

    mqtt_publish_json("subpanel_BWPubOut", &statsDoc);

    // Reset counters
    mqtt_BWPubOut_payload_bytes = 0;
    mqtt_BWPubOut_tcpip_bytes = 0;
    mqtt_publish_count = 0;
    last_bandwidth_report_time = current_time;
}

void mqtt_publish_BWCmdIn_stats() { // incoming bandwidth used per streetpoleEMS stat
    JsonDocument statsDoc;

    unsigned long current_time = millis();
    unsigned long elapsed_ms = current_time - last_bandwidth_report_time;
    float elapsed_sec = elapsed_ms / 1000.0;

    // Calculate average bits per second (bps) for incoming traffic
    unsigned long total_bits_in = mqtt_BWCmdIn_tcpip_bytes * 8;
    float avg_bps_in = (elapsed_sec > 0) ? total_bits_in / elapsed_sec : 0;

    statsDoc["interval_ms"] = BANDWIDTH_REPORT_INTERVAL_MS;
    statsDoc["cmdin_count"] = mqtt_cmd_count;
    statsDoc["payload_bytes"] = mqtt_BWCmdIn_payload_bytes;
    statsDoc["tcpip_bytes"] = mqtt_BWCmdIn_tcpip_bytes;
    statsDoc["avg_bps_in"] = (int)avg_bps_in;
    statsDoc["timestamp"] = now();

    mqtt_publish_json("subpanel_BWCmdIn", &statsDoc);

    // Reset counters
    mqtt_BWCmdIn_payload_bytes = 0;
    mqtt_BWCmdIn_tcpip_bytes = 0;
    mqtt_cmd_count = 0;
}


// Method to publish json blob in a mqtt subtopic
void mqtt_publish_json(const char* subtopic, const JsonDocument* payload) {
    // Use stack buffers where possible to reduce heap fragmentation from String objects
    size_t payload_len = measureJson(*payload);
    if (payload_len >= MAX_DATA_LEN) {
        Serial.printf("MQTT publish: payload too large subtopic=%s size=%u max=%u\n",
                      subtopic, (unsigned)payload_len, (unsigned)MAX_DATA_LEN);
        return;
    }

    // Serialize JSON directly to char buffer - avoids intermediate String allocation
    static char data[MAX_DATA_LEN];
    serializeJson(*payload, data, sizeof(data));
    
    // Build topic on stack buffer - avoid String concatenation for reduced heap usage
    char topicBuf[256];
    int topic_len = snprintf(topicBuf, sizeof(topicBuf), "%s%s",
                             topic_device.c_str(), subtopic);

    if (topic_len < 0 || topic_len >= (int)sizeof(topicBuf)) {
        Serial.println("MQTT publish: topic buffer overflow");
        return;
    }

    if (!mqttclient.publish(topicBuf, data, true)) {
        Serial.printf("MQTT publish: failed topic=%s size=%u state=%d connected=%s\n",
                      topicBuf, (unsigned)payload_len, mqttclient.state(),
                      mqttclient.connected() ? "yes" : "no");
    } else { // update stats on mqtt bandwidth used per streetpoleEMS
        mqtt_BWPubOut_payload_bytes += payload_len;
        mqtt_BWPubOut_tcpip_bytes += payload_len + 60; // TCP/IP+MQTT overhead
        mqtt_publish_count++;
    }

#ifdef ENABLE_DEBUG
    if (topic_debug) {
        Serial.printf("topic: %s, data: %s\n", topicBuf, data);
    }
#endif
}


void mqtt_publish_retained_value(const char* subtopic, const char* payload) {
    char topicBuf[256];
    int topic_len = snprintf(topicBuf, sizeof(topicBuf), "%s%s",
                             topic_device.c_str(), subtopic);

    if (topic_len < 0 || topic_len >= (int)sizeof(topicBuf)) {
        Serial.println("MQTT publish: topic buffer overflow");
        return;
    }

    const size_t payload_len = strlen(payload);
    if (!mqttclient.publish(topicBuf, payload, true)) {
        Serial.printf("MQTT publish: failed topic=%s size=%u state=%d connected=%s\n",
                      topicBuf, (unsigned)payload_len, mqttclient.state(),
                      mqttclient.connected() ? "yes" : "no");
    } else {
        mqtt_BWPubOut_payload_bytes += payload_len;
        mqtt_BWPubOut_tcpip_bytes += payload_len + 60;
        mqtt_publish_count++;
    }

#ifdef ENABLE_DEBUG
    if (topic_debug) {
        Serial.printf("topic: %s, data: %s\n", topicBuf, payload);
    }
#endif
}

static bool s_feeder_connected = false;
static uint32_t s_feeder_mated_at_ts = 0;  // epoch seconds of the current mating; 0 if not mated
static uint32_t s_feeder_first_bonded_ts = 0;  // epoch seconds of the first-ever mating to this feeder_id; persists across reconnects, 0 until first mating this boot
static char s_dtm_node_id[32] = "";
static char s_dtm_lan_ip[16] = "";
static float s_dtm_latitude = 0;
static float s_dtm_longitude = 0;
static char s_dtm_location_text[32] = "";

void mqtt_publish_lvfeeder(bool connected, const char* feeder_id) {
    s_feeder_connected = connected;
    const char* state_str = connected ? "connected" : (feeder_id[0] ? "progressing_awaiting_host" : "disconnected");
    JsonDocument doc;
    doc["state"] = state_str;
    doc["feeder_id"] = feeder_id;
    doc["mated_at"] = s_feeder_mated_at_ts;
    doc["first_bonded_at"] = s_feeder_first_bonded_ts;
    doc["dtm_node_id"] = s_dtm_node_id;
    doc["dtm_lan_ip"] = s_dtm_lan_ip;
    doc["dtm_latitude"] = s_dtm_latitude;
    doc["dtm_longitude"] = s_dtm_longitude;
    doc["dtm_location_text"] = s_dtm_location_text;
    char buf[320];
    serializeJson(doc, buf, sizeof(buf));
    mqtt_publish_retained_value("lvfeeder", buf);
}

static bool feeder_state_is_connected() { return s_feeder_connected; }

static bool match_dtm_lvfeeder_topic(const char* topic) {
  static const char* const kRoot = DTM_EMS_TOPIC_ROOT "/";
  size_t root_len = strlen(kRoot);
  if (strncmp(topic, kRoot, root_len) != 0) return false;
  const char* after_root = topic + root_len;
  const char* slash = strchr(after_root, '/');
  if (!slash) return false;
  return strcmp(slash, "/dtmami/lvfeeder") == 0;
}

static void handle_dtm_lvfeeder_message(const char* payload_json) {
  JsonDocument doc;
  if (deserializeJson(doc, payload_json)) {
    mqtt_publish_lvfeeder(false, ems_env_cache.feeder_id);
    return;
  }

  const char* feeder_id = doc["feeder_id"] | "";
  if (feeder_id[0] != '\0' && ems_env_cache.feeder_id[0] == '\0') {
    ems_env_cache.setFeederId(feeder_id);
    Serial.printf("MQTT: feeder_id auto-adopted from DTM-EMS broadcast: '%s'\n", feeder_id);
    mqtt_publish_lvfeeder(false, feeder_id);
  }

  JsonArrayConst tracked = doc["tracked"].as<JsonArrayConst>();
  for (JsonObjectConst entry : tracked) {
    const char* node_id = entry["node_id"] | "";
    if (strcmp(node_id, getDeviceID()) == 0) {
      if (!feeder_state_is_connected()) {
        s_feeder_mated_at_ts = now();
        Serial.printf("MQTT: feeder_id mated: '%s' at %lu\n", feeder_id, (unsigned long)s_feeder_mated_at_ts);
      }
      if (s_feeder_first_bonded_ts == 0) {
        s_feeder_first_bonded_ts = s_feeder_mated_at_ts;
      }
      strncpy(s_dtm_node_id, doc["node_id"] | "", sizeof(s_dtm_node_id) - 1);
      s_dtm_node_id[sizeof(s_dtm_node_id) - 1] = 0;
      strncpy(s_dtm_lan_ip, doc["lan_ip"] | "", sizeof(s_dtm_lan_ip) - 1);
      s_dtm_lan_ip[sizeof(s_dtm_lan_ip) - 1] = 0;
      s_dtm_latitude = doc["latitude"] | 0.0f;
      s_dtm_longitude = doc["longitude"] | 0.0f;
      strncpy(s_dtm_location_text, doc["location_text"] | "", sizeof(s_dtm_location_text) - 1);
      s_dtm_location_text[sizeof(s_dtm_location_text) - 1] = 0;
      mqtt_publish_lvfeeder(true, feeder_id);
      return;
    }
  }
  if (feeder_state_is_connected()) {
    Serial.println("MQTT: feeder_id no longer mated - this cabinet dropped off the tracked list");
    s_feeder_mated_at_ts = 0;
  }
  mqtt_publish_lvfeeder(false, feeder_id);
}

void mqtt_clear_retained_value(const char* subtopic) {
    char topicBuf[256];
    int topic_len = snprintf(topicBuf, sizeof(topicBuf), "%s%s",
                             topic_device.c_str(), subtopic);

    if (topic_len < 0 || topic_len >= (int)sizeof(topicBuf)) {
        Serial.println("MQTT retained clear: topic buffer overflow");
        return;
    }

    if (!mqttclient.publish(topicBuf, "", true)) {
        Serial.printf("MQTT retained clear: failed topic=%s state=%d connected=%s\n",
                      topicBuf, mqttclient.state(),
                      mqttclient.connected() ? "yes" : "no");
    }

#ifdef ENABLE_DEBUG
    if (topic_debug) {
        Serial.printf("MQTT retained clear: topic: %s\n", topicBuf);
    }
#endif
}


//pull apart a comma-sep colon-delim name:value string and publish the name:value pairs under 'subtopic'
void mqtt_publish_comma_sep_colon_delim(const char* subtopic, const char * data) {
    char topicBuf[256];
    char buf[256];
    Serial.printf("MQTT publish: size:%d chars", strlen(data));
    do {
      int pos = strcspn(data, ":");
      strncpy(buf, data, pos);
      buf[pos] = 0;
      int topic_len = snprintf(topicBuf, sizeof(topicBuf), "%s%s/%s",
                               topic_device.c_str(), subtopic, buf);
      //topic_ptr[pos] = 0;
      data += pos;
      if (*data++ == 0) {
        break;
      }

      pos = strcspn(data, ",");
      strncpy(mqtt_data, data, pos);
      mqtt_data[pos] = 0;
      data += pos;

      if (!mqttclient.publish(topicBuf, mqtt_data, true)) {
       Serial.println("MQTT publish: failed");
      }
#ifdef ENABLE_DEBUG
      if (topic_debug) {
        Serial.printf("topic: %s, data: %s\n", topicBuf, mqtt_data);
      }
#endif
    } while (*data++ != 0);
}

// -------------------------------------------------------------------
// Command handlers — one function per command keyword.
// Each receives the parsed JSON document so it can extract parameters.
// -------------------------------------------------------------------
static void cmd_report  (const JsonDocument&) { Serial.printf("matched \"report\"\n");   }
static void cmd_meter   (const JsonDocument&) { Serial.printf("matched \"meter\"\n");    }
static void cmd_bms     (const JsonDocument&) { Serial.printf("matched \"bms\"\n");      }
static void cmd_inverter(const JsonDocument&) { Serial.printf("matched \"inverter\"\n"); }

/**
 * Broadcast operating-mode status (service_mode.h).
 *
 *   {"cmd":"service_mode","mode":"commissioning"}             - hold for 30 min (default)
 *   {"cmd":"service_mode","mode":"installer_inservice","minutes":90} - hold for 90 min (clamped to 240)
 *   {"cmd":"service_mode","mode":"lab_test"}
 *   {"cmd":"service_mode","mode":"in_service"}                - revert immediately
 */
static void cmd_service_mode(const JsonDocument& doc) {
    EmsServiceMode mode = service_mode_from_name(doc["mode"] | "in_service");
    uint32_t minutes = doc["minutes"] | 30;
    service_mode_set(mode, minutes);
    Serial.printf("service_mode cmd: now '%s'\n", service_mode_name(service_mode_current()));
}

static void cmd_feeder_id(const JsonDocument& doc) {
    const char* id = doc["value"] | "";
    ems_env_cache.setFeederId(id);
    Serial.printf("feeder_id cmd: set to '%s'\n", id);
    mqtt_publish_lvfeeder(false, id);
}

#ifdef ENABLE_RELAYS
/**
 * MQTT relay command examples on openami/<device_id>/cmd.
 *
 * Direct actuation:
 *   {"cmd":"relay","address":2,"state":"open"}
 *   {"cmd":"relay","address":2,"state":"close"}
 *   {"cmd":"relay","address":15,"state":"open"}
 *
 * Tenant policy thresholds:
 *   {"cmd":"relay","address":2,"kw_limit":3.0}
 *   {"cmd":"relay","address":2,"kwh_limit":12.0}
 *   {"cmd":"relay","address":2,"kw_limit":3.0,"kwh_limit":12.0,"class":"essential"}
 *   {"cmd":"relay","address":2,"kw_limit":1.5,"class":"best_effort"}
 *   {"cmd":"relay","address":2,"class":"null"}
 *   {"cmd":"relay","address":2,"kw_limit":3.0,"warning_ms":60000,"excess_ms":120000}
 *
 * address is the SSR relay id. With the default two 8-channel SSR boards,
 * valid addresses are 0-15. The first SSR_TENANT_RELAY_COUNT addresses map
 * to tenant disconnect relays; remaining relays are accessory/spare outputs.
 * Service classes: null, best_effort, normal, urgent, important, essential, critical.
 */
static void cmd_relay(const JsonDocument& doc) {
    if (!doc["address"].is<int>()) {
        Serial.println("relay cmd: missing or invalid 'address'");
        return;
    }
    int address = doc["address"].as<int>();
    if (address < 0 || address >= get_i2c_ssr_channel_count()) {
        Serial.printf("relay cmd: address %d out of range 0-%u\n", address, get_i2c_ssr_channel_count() - 1);
        return;
    }

    bool has_state = doc["state"].is<const char*>();
    bool has_kwh   = doc["kwh_limit"].is<float>() || doc["kwh_limit"].is<int>();
    bool has_kw    = doc["kw_limit"].is<float>()  || doc["kw_limit"].is<int>();
    bool has_warning_ms = doc["warning_ms"].is<int>();
    bool has_excess_ms = doc["excess_ms"].is<int>();
    bool has_class = doc["class"].is<const char*>() || doc["service_class"].is<const char*>();

    if (has_state && (has_kwh || has_kw || has_warning_ms || has_excess_ms || has_class)) {
        Serial.println("relay cmd: 'state' is mutually exclusive with policy fields");
        return;
    }
    if (!has_state && !has_kwh && !has_kw && !has_warning_ms && !has_excess_ms && !has_class) {
        Serial.println("relay cmd: must provide 'state', 'kwh_limit', 'kw_limit', or policy metadata");
        return;
    }

    if (has_state) {
        const char* state = doc["state"].as<const char*>();
        bool closed;
        if (strcmp(state, "close") == 0 || strcmp(state, "closed") == 0 || strcmp(state, "on") == 0) {
            closed = true;
        } else if (strcmp(state, "open") == 0 || strcmp(state, "off") == 0) {
            closed = false;
        } else {
            Serial.printf("relay cmd: unsupported state '%s' (use open/close)\n", state);
            return;
        }
        if (!set_i2c_ssr_channel((uint8_t)address, closed)) {
            Serial.printf("relay cmd: ch %d state='%s' I2C write failed\n", address, state);
            return;
        }
        Serial.printf("relay cmd: ch %d direct state='%s'\n", address, closed ? "close" : "open");
        return;
    }

    RelayRule rule = get_relay_rule((uint8_t)address);
    if (has_kwh) rule.kwh_limit = doc["kwh_limit"].as<float>();
    if (has_kw) rule.kw_limit = doc["kw_limit"].as<float>();
    if (has_warning_ms) rule.warning_grace_ms = (uint32_t)doc["warning_ms"].as<int>();
    if (has_excess_ms) rule.excess_trip_ms = (uint32_t)doc["excess_ms"].as<int>();
    if (doc["class"].is<const char*>()) {
        rule.service_class = tenant_service_class_from_string(doc["class"].as<const char*>());
    } else if (doc["service_class"].is<const char*>()) {
        rule.service_class = tenant_service_class_from_string(doc["service_class"].as<const char*>());
    }
    set_relay_rule((uint8_t)address, rule);

    Serial.println("relay rules:");
    for (uint8_t ch = 0; ch < get_i2c_ssr_channel_count(); ch++) {
        RelayRule r = get_relay_rule(ch);
        Serial.printf("  ch %d: class=%s kwh_limit=%.2f kw_limit=%.2f warning_ms=%lu excess_ms=%lu warning=%s tripped=%s closed=%s\n",
                      ch, tenant_service_class_name(r.service_class), r.kwh_limit, r.kw_limit,
                      (unsigned long)r.warning_grace_ms, (unsigned long)r.excess_trip_ms,
                      r.warning_alert_given ? "yes" : "no", r.tripped ? "yes" : "no",
                      r.closed ? "yes" : "no");
    }
}

/**
 * MQTT env automation command examples on openami/<device_id>/cmd.
 *
 * Configure a trigger:
 *   {"cmd":"env_relay","trigger":"cold","threshold_c":5.0,"hysteresis_c":1.5,"relay":3}
 *   {"cmd":"env_relay","trigger":"heat","threshold_c":35.0,"hysteresis_c":1.5,"relay":4}
 *   {"cmd":"env_relay","trigger":"humid","threshold_pct":80.0,"hysteresis_pct":15.0,"relay":5}
 *
 * Disable a trigger (relay assignment is kept, threshold cleared):
 *   {"cmd":"env_relay","trigger":"heat","enabled":false}
 *
 * trigger is one of "cold"/"heat"/"humid" (temperature triggers use
 * threshold_c/hysteresis_c; humid uses threshold_pct/hysteresis_pct).
 * hysteresis defaults: 1.5C for cold/heat, 15% for humid - see
 * EnvAutomationRule (env_automation.h).
 */
static void cmd_env_relay(const JsonDocument& doc) {
    const char* trigger = doc["trigger"] | "";
    EnvAutomationRule rule = get_env_automation_rule();

    if (strcmp(trigger, "cold") == 0) {
        if (doc["enabled"].is<bool>() && !doc["enabled"].as<bool>()) {
            rule.cold_trigger_c = NAN;
        } else if (doc["threshold_c"].is<float>() || doc["threshold_c"].is<int>()) {
            rule.cold_trigger_c = doc["threshold_c"].as<float>();
        }
        if (doc["hysteresis_c"].is<float>() || doc["hysteresis_c"].is<int>()) {
            rule.cold_hysteresis_c = doc["hysteresis_c"].as<float>();
        }
        if (doc["relay"].is<int>()) rule.cold_relay = (uint8_t)doc["relay"].as<int>();
    } else if (strcmp(trigger, "heat") == 0) {
        if (doc["enabled"].is<bool>() && !doc["enabled"].as<bool>()) {
            rule.heat_trigger_c = NAN;
        } else if (doc["threshold_c"].is<float>() || doc["threshold_c"].is<int>()) {
            rule.heat_trigger_c = doc["threshold_c"].as<float>();
        }
        if (doc["hysteresis_c"].is<float>() || doc["hysteresis_c"].is<int>()) {
            rule.heat_hysteresis_c = doc["hysteresis_c"].as<float>();
        }
        if (doc["relay"].is<int>()) rule.heat_relay = (uint8_t)doc["relay"].as<int>();
    } else if (strcmp(trigger, "humid") == 0) {
        if (doc["enabled"].is<bool>() && !doc["enabled"].as<bool>()) {
            rule.humid_trigger_pct = NAN;
        } else if (doc["threshold_pct"].is<float>() || doc["threshold_pct"].is<int>()) {
            rule.humid_trigger_pct = doc["threshold_pct"].as<float>();
        }
        if (doc["hysteresis_pct"].is<float>() || doc["hysteresis_pct"].is<int>()) {
            rule.humid_hysteresis_pct = doc["hysteresis_pct"].as<float>();
        }
        if (doc["relay"].is<int>()) rule.humid_relay = (uint8_t)doc["relay"].as<int>();
    } else {
        Serial.printf("env_relay cmd: unknown trigger '%s' (use cold/heat/humid)\n", trigger);
        return;
    }

    set_env_automation_rule(rule);
    rule = get_env_automation_rule();
    Serial.printf("env_relay rules: cold trigger=%.1fC hyst=%.1fC relay=%u active=%s | "
                  "heat trigger=%.1fC hyst=%.1fC relay=%u active=%s | "
                  "humid trigger=%.1f%% hyst=%.1f%% relay=%u active=%s\n",
                  rule.cold_trigger_c, rule.cold_hysteresis_c, rule.cold_relay, rule.cold_active ? "yes" : "no",
                  rule.heat_trigger_c, rule.heat_hysteresis_c, rule.heat_relay, rule.heat_active ? "yes" : "no",
                  rule.humid_trigger_pct, rule.humid_hysteresis_pct, rule.humid_relay, rule.humid_active ? "yes" : "no");
}
#endif // ENABLE_RELAYS

// Dispatch table — add new {keyword, handler} rows here to extend.
typedef void (*cmd_handler_t)(const JsonDocument&);
struct CmdEntry { const char* keyword; cmd_handler_t handler; };
static const CmdEntry cmd_table[] = {
  { "report",   cmd_report   },
  { "meter",    cmd_meter    },
  { "bms",      cmd_bms      },
  { "inverter", cmd_inverter },
  { "service_mode",   cmd_service_mode   },
  { "feeder_id",      cmd_feeder_id      },
#ifdef ENABLE_RELAYS
  { "relay",      cmd_relay      },
  { "env_relay",  cmd_env_relay  },
#endif
};

// Subscriber callback
//
// We're subscribed to the following topics:
// <top>/<device_id>/cmd
// <DTM_EMS_TOPIC_ROOT>/+/dtmami/lvfeeder (topic_dtm_lvfeeder_wildcard)
//
//TODO add a few lines where the mqtt_cmd_count stat is incremented
//
void subscriber_callback(char* topic, uint8_t* payload, unsigned int length) {
  //sanity
  if (length > 2048) {
    Serial.printf("MQTT CALLBACK: not handled: payload len overrun:%d\n", length);
    return;
  }

  if (match_dtm_lvfeeder_topic(topic)) {
    char payload_buf[length+1] = {0};
    strncpy(payload_buf, (char*)payload, length);
    payload_buf[length] = '\0';
    handle_dtm_lvfeeder_message(payload_buf);
    return;
  }

  if (strcmp(topic, topic_cmd.c_str()) == 0) {
    mqtt_cmd_count++;                   // <-- stat to INCREMENT Cmd inbound COUNT HERE
    mqtt_BWCmdIn_payload_bytes += length;            // Count the raw payload size
    mqtt_BWCmdIn_tcpip_bytes += length + 60;         // Add estimated MQTT+TCP/IP overhead
    char payload_buf[length+1] = {0};
    strncpy(payload_buf, (char*)payload, length);
    payload_buf[length] = '\0';         //ensure null-termination
    Serial.printf("\n***MQTT CALLBACK: topic '%s', payload '%s'\n", topic, payload_buf);

    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, payload_buf);
    if (err) {
      Serial.printf("MQTT CALLBACK: JSON parse error: %s\n", err.c_str());
      return;
    }
    const char* cmd = doc["cmd"] | "";
    bool matched = false;
    for (size_t i = 0; i < sizeof(cmd_table) / sizeof(cmd_table[0]); i++) {
      if (strcmp(cmd, cmd_table[i].keyword) == 0) {
        cmd_table[i].handler(doc);
        matched = true;
        break;
      }
    }
    if (!matched) {
      Serial.printf("MQTT CALLBACK: no match for cmd '%s'\n", cmd);
    }
  }
}

void setup_mqtt_client() {
  generateTopics();
  mqttclient.setCallback(subscriber_callback);
  if (!mqtt_connect()) {
    delay(250);
    if (!mqtt_connect()) {
      delay(500);
      if (!mqtt_connect()) {
        Serial.println("MQTT: FAILED TO CONNECT");
        return;
      }
    }
  }
  mqtt_interval_ts = now();
}

// ---------------------------------------------------------------------------
// Change-driven publishing for the per-tenant meter topics
// ---------------------------------------------------------------------------
// A fixed MQTTPublish_meter_group_rate (2 min) means switching a load on or off
// is invisible for up to two minutes, even though the meters are polled every
// 3 s. These helpers let a meaningful change publish immediately, while the
// interval stays as a heartbeat so a quiet channel still reports periodically.
//
// Deadbands keep this from becoming a firehose on CT noise: a channel must move
// by more than BOTH an absolute floor and a relative fraction to count. The
// absolute floor stops a near-zero channel chattering; the relative term stops a
// heavily loaded channel republishing on trivial wobble.
//
// MQTT_METER_MIN_INTERVAL_MS is a per-meter rate limit so a rapidly changing
// load cannot publish faster than the link can carry — important on the
// bandwidth-constrained G3/PLC/LoRa transports this is aimed at.

#ifndef MQTT_METER_DELTA_AMPS
#define MQTT_METER_DELTA_AMPS 0.10f      // absolute current deadband (A)
#endif
#ifndef MQTT_METER_DELTA_WATTS
#define MQTT_METER_DELTA_WATTS 25.0f     // absolute active-power deadband (W)
#endif
#ifndef MQTT_METER_DELTA_FRACTION
#define MQTT_METER_DELTA_FRACTION 0.05f  // relative deadband (5%)
#endif
#ifndef MQTT_METER_MIN_INTERVAL_MS
#define MQTT_METER_MIN_INTERVAL_MS 3000  // per-meter rate limit
#endif

struct MeterPublishState {
    float         last_current = 0.0f;   // A
    float         last_power_w = 0.0f;   // W
    unsigned long last_publish_ms = 0;
    bool          seeded = false;
};
static MeterPublishState meter_pub[MODBUS_NUM_METERS];

// True when this meter has moved enough to be worth a message right now.
static bool meter_changed(int i, const PowerData &r, unsigned long nowMs) {
    MeterPublishState &st = meter_pub[i];
    if (!st.seeded) return true;                       // first sight always publishes
    if (nowMs - st.last_publish_ms < MQTT_METER_MIN_INTERVAL_MS) return false;

    const float now_w  = r.active_power * 1000.0f;     // data model holds kW
    const float d_amps = fabsf(r.current - st.last_current);
    const float d_watts = fabsf(now_w - st.last_power_w);

    // Relative term is measured against the larger of the two samples so a
    // fall to zero is judged against the load that was there, not against zero.
    const float ref_a = fmaxf(fabsf(r.current), fabsf(st.last_current));
    const float ref_w = fmaxf(fabsf(now_w),     fabsf(st.last_power_w));

    const bool amps_moved  = (d_amps  > MQTT_METER_DELTA_AMPS)
                          && (d_amps  > ref_a * MQTT_METER_DELTA_FRACTION);
    const bool watts_moved = (d_watts > MQTT_METER_DELTA_WATTS)
                          && (d_watts > ref_w * MQTT_METER_DELTA_FRACTION);
    return amps_moved || watts_moved;
}

static void meter_publish_mark(int i, const PowerData &r, unsigned long nowMs) {
    meter_pub[i].last_current    = r.current;
    meter_pub[i].last_power_w    = r.active_power * 1000.0f;
    meter_pub[i].last_publish_ms = nowMs;
    meter_pub[i].seeded          = true;
}

// ---------------------------------------------------------------------------
// Change-driven publishing for subpanel_ENV - same shape as the per-meter
// helpers above (heartbeat interval + deadband-gated early publish), slowed
// to a 5 min heartbeat (MQTTPublish_env_rate, config.cpp) 18 Dec 2026 since
// cabinet temp/humidity don't need a 10 s poll rate - but door_open and the
// wifi/eth/CircuitSetup connectivity flags are state transitions that should
// still publish immediately, not wait up to 5 minutes.
// ---------------------------------------------------------------------------
#ifndef MQTT_ENV_DELTA_TEMP_C
#define MQTT_ENV_DELTA_TEMP_C 0.5f       // cabinet temperature deadband (deg C)
#endif
#ifndef MQTT_ENV_DELTA_HUMIDITY_PCT
#define MQTT_ENV_DELTA_HUMIDITY_PCT 2.0f // cabinet humidity deadband (%RH)
#endif
#ifndef MQTT_ENV_MIN_INTERVAL_MS
#define MQTT_ENV_MIN_INTERVAL_MS 10000   // rate limit for change-triggered publishes
#endif

struct EnvPublishState {
    float         last_temp_c = 0.0f;
    float         last_humidity_pct = 0.0f;
    bool          last_door_open = false;
    bool          last_wifi_up = false;
    bool          last_eth_up = false;
    bool          last_cs_ok_0 = false;
    bool          last_cs_ok_1 = false;
    unsigned long last_publish_ms = 0;
    bool          seeded = false;
};
static EnvPublishState env_pub;

// True when the cabinet environment or any connectivity/board status flag
// has moved enough to be worth a message right now, independent of the
// heartbeat interval. door_open and the up/down flags are state transitions
// (always "changed" the instant they flip, no deadband) since a cabinet
// tamper event or a board going offline shouldn't wait for the next
// heartbeat; temperature/humidity use a deadband so normal drift doesn't
// retrigger every poll.
static bool env_changed(unsigned long nowMs) {
    if (!env_pub.seeded) return true;
    if (nowMs - env_pub.last_publish_ms < MQTT_ENV_MIN_INTERVAL_MS) return false;

    const bool wifi_up =
#ifdef ENABLE_WIFI
        wifi_client_connected();
#else
        false;
#endif
    const bool eth_up =
#ifdef ENABLE_ETHERNET
        ethernet_connected();
#else
        false;
#endif
    const bool cs_ok_0 =
#ifdef METER_TYPE_ATM90E32
        atm90e32_board_ok(0);
#else
        false;
#endif
    const bool cs_ok_1 =
#ifdef METER_TYPE_ATM90E32
        atm90e32_board_ok(1);
#else
        false;
#endif

    if (ems_env_cache.door_open != env_pub.last_door_open) return true;
    if (wifi_up != env_pub.last_wifi_up) return true;
    if (eth_up != env_pub.last_eth_up) return true;
    if (cs_ok_0 != env_pub.last_cs_ok_0) return true;
    if (cs_ok_1 != env_pub.last_cs_ok_1) return true;
    if (fabsf(ems_env_cache.temperature_C - env_pub.last_temp_c) > MQTT_ENV_DELTA_TEMP_C) return true;
    if (fabsf(ems_env_cache.humidity_percent - env_pub.last_humidity_pct) > MQTT_ENV_DELTA_HUMIDITY_PCT) return true;
    return false;
}

static void env_publish_mark(unsigned long nowMs) {
    env_pub.last_temp_c        = ems_env_cache.temperature_C;
    env_pub.last_humidity_pct  = ems_env_cache.humidity_percent;
    env_pub.last_door_open     = ems_env_cache.door_open;
#ifdef ENABLE_WIFI
    env_pub.last_wifi_up       = wifi_client_connected();
#endif
#ifdef ENABLE_ETHERNET
    env_pub.last_eth_up        = ethernet_connected();
#endif
#ifdef METER_TYPE_ATM90E32
    env_pub.last_cs_ok_0       = atm90e32_board_ok(0);
    env_pub.last_cs_ok_1       = atm90e32_board_ok(1);
#endif
    env_pub.last_publish_ms    = nowMs;
    env_pub.seeded             = true;
}

// ---------------------------------------------------------------------------
// Change-driven publishing for subpanel_RCMleaks - same shape again, slowed
// to a 15 min heartbeat (MQTTPublish_leakage_rate, config.cpp) 18 Dec 2026,
// replacing the TODO that used to sit on this publish call. A fault
// transition (threshold crossed, either direction) always publishes
// immediately; the mA deadband otherwise keeps ramp/noise from retriggering
// every poll.
// ---------------------------------------------------------------------------
#ifndef MQTT_LEAKAGE_DELTA_MA
#define MQTT_LEAKAGE_DELTA_MA 1.0f       // leakage current deadband (mA)
#endif
#ifndef MQTT_LEAKAGE_MIN_INTERVAL_MS
#define MQTT_LEAKAGE_MIN_INTERVAL_MS 10000
#endif

struct LeakagePublishState {
    float         last_ac_sin_ma = 0.0f;
    float         last_ac_pulse_ma = 0.0f;
    bool          last_ac_sin_fault = false;
    bool          last_ac_pulse_fault = false;
    unsigned long last_publish_ms = 0;
    bool          seeded = false;
};
static LeakagePublishState leakage_pub;

static bool leakage_changed(unsigned long nowMs) {
#if defined(ENABLE_MODBUS_MASTER) && defined(ENABLE_LEAKAGE_MD0630)
    const LeakageModel& m = get_leakage_model();
#else
    LeakageModel m;  // no leakage sensor configured - always defaults, never "changed"
#endif
    if (!leakage_pub.seeded) return true;
    if (nowMs - leakage_pub.last_publish_ms < MQTT_LEAKAGE_MIN_INTERVAL_MS) return false;

    if (m.acSinusoidal.inFault != leakage_pub.last_ac_sin_fault) return true;
    if (m.acPulsating.inFault  != leakage_pub.last_ac_pulse_fault) return true;
    if (fabsf(m.acSinusoidal.value_mA - leakage_pub.last_ac_sin_ma) > MQTT_LEAKAGE_DELTA_MA) return true;
    if (fabsf(m.acPulsating.value_mA  - leakage_pub.last_ac_pulse_ma) > MQTT_LEAKAGE_DELTA_MA) return true;
    return false;
}

static void leakage_publish_mark(unsigned long nowMs) {
#if defined(ENABLE_MODBUS_MASTER) && defined(ENABLE_LEAKAGE_MD0630)
    const LeakageModel& m = get_leakage_model();
#else
    LeakageModel m;
#endif
    leakage_pub.last_ac_sin_ma     = m.acSinusoidal.value_mA;
    leakage_pub.last_ac_pulse_ma   = m.acPulsating.value_mA;
    leakage_pub.last_ac_sin_fault  = m.acSinusoidal.inFault;
    leakage_pub.last_ac_pulse_fault = m.acPulsating.inFault;
    leakage_pub.last_publish_ms    = nowMs;
    leakage_pub.seeded             = true;
}

void loop_mqtt() {
  uint32_t loop_timestamp = utc_now();
  const unsigned long nowMs = millis();
  static bool firstPublish = true;
  static unsigned long lastSubpanelMs = 0;
  static unsigned long lastMeterGroupMs = 0;
  static unsigned long lastEnvMs = 0;
  static unsigned long lastMfrMs = 0;
  static unsigned long lastCircuitSetupMs = 0;
  static unsigned long lastLeakageMs = 0;
  static unsigned long lastHarmonicsMs = 0;
  static unsigned long lastSsrMs = 0;
  static unsigned long lastStatusMs = 0;
  static unsigned long lastDiagMs = 0;
  static uint32_t lastDiagHourPublished = 0xFFFFFFFF;  // sentinel: never published
  static unsigned long lastFeederWaitWarnMs = 0;
  static unsigned long lastLvfeederHeartbeatMs = 0;

  // Self-expiring - run every loop_mqtt() tick (~1s, MQTTPublish_rootrate)
  // regardless of connection state, so a held service_mode auto-reverts
  // promptly even while the broker link is down.
  service_mode_poll();

      //mqtt_publish(input);
      if (mqttclient.connected()) {
      // Own-clock reminder, independent of whether any dtmami/lvfeeder
      // message has ever arrived (silence looks the same as "not mated
      // yet" otherwise) - fires at most every 15 min while unmated.
      if (!feeder_state_is_connected() && (nowMs - lastFeederWaitWarnMs >= 900000UL)) {
        lastFeederWaitWarnMs = nowMs;
        Serial.println("MQTT: still waiting to be mated to a DTM-EMS feeder_id (lvfeeder=disconnected)");
      }
      // Standalone re-announce on our own clock, independent of whether a
      // dtmami/lvfeeder message has ever arrived - otherwise this cabinet's
      // lvfeeder only republishes reactively, in response to hearing from
      // whichever DTM-EMS instance is currently broadcasting. A fresh/backup
      // DTM-EMS taking over (empty tracked[] roster, RAM-only) has nothing to
      // key off until this fires at least once. Matches DTM-EMS's own default
      // opendtm_publish_lvfeeder_interval_ms (300000ms/5min, config.json).
      if (nowMs - lastLvfeederHeartbeatMs >= 300000UL) {
        lastLvfeederHeartbeatMs = nowMs;
        mqtt_publish_lvfeeder(feeder_state_is_connected(), ems_env_cache.feeder_id);
      }
      if (service_mode_publish_needed()) {
        mqtt_publish_openami_status("connected");
        service_mode_mark_published();
      }

      // TODO not all telemetry has to publish on same loop iteration, different rates of publish , 
      // target requirement is publish on a adaptive meaningful rate is a lean bandwidth on the meshed G3/PLC/Wireless/LORA MAC/PHY future iteration
      auto publish_due = [&](unsigned long& lastMs, int intervalMs) {
        if (firstPublish || intervalMs <= 0 || nowMs - lastMs >= (unsigned long)intervalMs) {
          lastMs = nowMs;
          return true;
        }
        return false;
      };

       // First is to  publish Sunspec model 1 subpanel manufacture details TODO is 1 per day or per hour
      if (publish_due(lastMfrMs, MQTTPublish_mfr_rate)) {
      mqtt_publish_EMS_MFR(loop_timestamp);  //publish Sunspec model 1 manufacture details
      #ifdef ENABLE_DEBUG
      Serial.println("Published EMS Model 1 MFR Info");
      #endif
      }

      // publish real time subpanel cabinet environmetals such as temp/pressure/humid/  tamper and
      // TODO integrate shock and  loud noise and possily street pole image snapsot on demand from mqtt command
      // Heartbeat (now 5 min, config.cpp) covers the quiet case; env_changed()
      // publishes sooner on a door/connectivity transition or a temp/humidity
      // move past its deadband - same heartbeat-or-changed shape as the
      // per-meter publishing below.
      {
      const bool env_heartbeat = publish_due(lastEnvMs, MQTTPublish_env_rate);
      if (env_heartbeat || env_changed(nowMs)) {
      mqtt_publish_EMS_ENV(loop_timestamp);
      env_publish_mark(nowMs);
      #ifdef ENABLE_DEBUG
      Serial.printf("Published subpanel environmental data (%s)\n", env_heartbeat ? "heartbeat" : "changed");
      #endif
      }
      }

      if (publish_due(lastStatusMs, MQTTPublish_env_rate)) {
      mqtt_publish_openami_status("connected");
      #ifdef ENABLE_DEBUG
      Serial.println("Published OpenAMI connected status");
      #endif
      }

      if (publish_due(lastCircuitSetupMs, MQTTPublish_circuitsetup_rate)) {
      // Board- and per-IC-level ATM90E32 health are both inside this one
      // call now (see mqtt_publish_CircuitSetup()'s "ics"/"suspect_count"
      // fields) - no separate diagnostic publish alongside it.
      mqtt_publish_CircuitSetup(loop_timestamp);
      #ifdef ENABLE_DEBUG
      Serial.println("Published CircuitSetup meter mapping");
      #endif
      }

      // Hardware diagnostic alert - top-of-the-hour aligned once NTP has
      // synced (utc_time_is_valid(), time_utils.h), not just every
      // MQTTPublish_diag_rate ms from boot - otherwise this would drift to
      // whatever offset the device happened to boot at (e.g. always firing
      // at :37) instead of a predictable wall-clock time. Falls back to the
      // plain interval before sync completes so the alert isn't silently
      // starved during that window.
      if (utc_time_is_valid()) {
        const uint32_t currentHour = utc_now() / 3600;
        if (currentHour != lastDiagHourPublished) {
          lastDiagHourPublished = currentHour;
          mqtt_publish_HardwareDiag(loop_timestamp);
          #ifdef ENABLE_DEBUG
          Serial.println("Published hardware diagnostic alert (top of hour)");
          #endif
        }
      } else if (publish_due(lastDiagMs, MQTTPublish_diag_rate)) {
        mqtt_publish_HardwareDiag(loop_timestamp);
        #ifdef ENABLE_DEBUG
        Serial.println("Published hardware diagnostic alert (pre-NTP-sync fallback interval)");
        #endif
      }

#ifdef ENABLE_RELAYS
      if (publish_due(lastSsrMs, MQTTPublish_ssr_rate)) {
      mqtt_publish_SSR(loop_timestamp);
      #ifdef ENABLE_DEBUG
      Serial.println("Published SSR relay state");
      #endif
      }
#endif
      
    // TODO Next publish Sunspec model xyz subpanel DER nameplate capacity  rating 
      // mqtt_publish_EMS_Rated(readings[0]);  //publish Sunspec model xyza rating details
      // Serial.println("Published EMS nameplate");
       //TODO publish 1 or 3 phase OPENAMI per subpanel peer phase and per meter/tenant energy usage (TODO scope is consumed, generated, stored, transformed, distributed);
        //TODO  IF 3phase phase subpanel setup then - assume 3 phase subpanel 
#ifdef ENABLE_MODBUS_MASTER
      if (publish_due(lastSubpanelMs, MQTTPublish_subpanel_rate)) {
      mqtt_publish_EMS_3Ph(readings, MODBUS_NUM_METERS);  // publish Sunspec model 213 schema for the 3 phase subpanel
      // TODO else publish single phase subpanel totalizer metrics
      //  mqtt_publish_EMS_1Ph(readings[0]);  // publish Sunspec model 213 schema for the 1 phase subpanel
      #ifdef ENABLE_DEBUG
       Serial.println("Published EMS per Phase Totalizers");
      #endif
      }
       //next is publish EMS per phase Leakage - heartbeat slowed to 15 min
       //(config.cpp) 18 Dec 2026; leakage_changed() below is the adaptive-rate
       //TODO this used to be - publishes sooner on a fault transition or the
       //mA deadband moving, same heartbeat-or-changed shape as subpanel_ENV above.
      {
      const bool leakage_heartbeat = publish_due(lastLeakageMs, MQTTPublish_leakage_rate);
      if (leakage_heartbeat || leakage_changed(nowMs)) {
      mqtt_publish_Leakage("", readings[0]);
      leakage_publish_mark(nowMs);
      #ifdef ENABLE_DEBUG
      Serial.printf("Published per phase leakage (%s)\n", leakage_heartbeat ? "heartbeat" : "changed");
      #endif
      }
      }

      //next is publish EMS per phase Harmonics , TODO adpative rate: if leakage is non zero or leakage fault or leakage changed
      if (publish_due(lastHarmonicsMs, MQTTPublish_harmonics_rate)) {
      mqtt_publish_Harmonics(loop_timestamp);
      #ifdef ENABLE_DEBUG
      Serial.println("Published per phase Harmonics");
      #endif
      }

    // next is loop over the subpanel per tenant meters   
    // Heartbeat covers every meter on the configured interval; between
    // heartbeats an individual meter publishes as soon as it moves meaningfully.
    const bool meter_heartbeat = publish_due(lastMeterGroupMs, MQTTPublish_meter_group_rate);
    for(int i=0;i<MODBUS_NUM_METERS;i++) {
          const bool changed = meter_changed(i, readings[i], nowMs);
          if (!meter_heartbeat && !changed) continue;
          mqtt_publish_Meter(i, readings[i]);
          meter_publish_mark(i, readings[i], nowMs);
          // TODO add modbus node number and per meter leakage RCD Fault in the readings powerdata
          #ifdef ENABLE_DEBUG
          Serial.printf("Published tenant meter %d (%s: %.3fA %.1fW)\n",
                        i, meter_heartbeat ? "heartbeat" : "changed",
                        readings[i].current, readings[i].active_power * 1000.0f);
          #endif
        }
#endif // ENABLE_MODBUS_MASTER
      firstPublish = false;
      } else {
        Serial.println("MQTT not connected!");
      }
      mqtt_interval_ts = nowMs;
    if (nowMs - last_bandwidth_report_time >= BANDWIDTH_REPORT_INTERVAL_MS) {
     mqtt_publish_BWPubOut_stats();
     mqtt_publish_BWCmdIn_stats();
     // Note: last_bandwidth_report_time is already reset inside
     // mqtt_publish_BWPubOut_stats(); do not reset it again here.
     #ifdef ENABLE_DEBUG
     Serial.println("Published stats/bandwidth");
     #endif
    }
}

void poll_mqtt() {
    mqttclient.loop();
}

void maintain_mqtt_connection() {
    if (!mqttclient.connected()) {
        const int st = mqttclient.state();
        Serial.printf("MQTT: connection lost to %s:%d - state %d: %s - reconnecting\r\n",
                      MQTT_SERVER, MQTT_PORT, st, mqtt_state_str(st));
        mqtt_connect();
    }
}

void mqtt_restart()
{
  if (mqttclient.connected()) {
    mqtt_publish_openami_status("disconnected");
    mqttclient.disconnect();
  }
}

boolean mqtt_connected()
{
  return mqttclient.connected();
}


// TODO add door contact/tamper and publish in OPENAMI EMS nde subtopic
void mqtt_publish_door_opened() {
  JsonDocument jsonDoc;
  jsonDoc["state"] = "open";
  jsonDoc["timestamp"] = utc_now();
  jsonDoc["time_sync_valid"] = utc_time_is_valid();
  mqtt_publish_json("door", &jsonDoc);
}

void mqtt_publish_door_closed() {
  JsonDocument jsonDoc;
  jsonDoc["state"] = "closed";
  jsonDoc["timestamp"] = utc_now();
  jsonDoc["time_sync_valid"] = utc_time_is_valid();
  mqtt_publish_json("door", &jsonDoc);
}

#endif // ENABLE_MQTT
