/*
 * EMS_ENV_Model
 * ------------------------------
 * Captures environmental runtime conditions for EMS subpanels.
 * Includes support for:
 *  - Temperature and humidity via Modbus node 99 or I2C sensor
 *  - Tamper switch status via GPIO input
 *  - Time tracking for door open duration and last updates
 *  - JSON export for MQTT publication intervals
 *
 * Created by: NESL.Energy Engineering Team
 * Created on: 2025-06-15
 * Modified by: Glenn G Algie, 2025-07-31
 */

#ifndef EMS_ENV_MODEL_H
#define EMS_ENV_MODEL_H

#include <ArduinoJson.h>
#include <Wire.h>
#include <time_utils.h>

struct EMS_ENV_Model {
    uint16_t model_id = 998;   // Custom EMS environment model ID
    uint16_t length = 13;       // 13 fields , Adjustable length as needed

    // Cached environmental state
    float temperature_C = 0.0;
    float humidity_percent = 0.0;
    bool door_open = false;     // True = open, False = closed
    unsigned long timestamp_ms = 0; // Diagnostic uptime of last update
    uint32_t last_seen_at = 0; // UTC epoch seconds of newest environment observation
    uint32_t temperature_observed_at = 0;
    uint32_t humidity_observed_at = 0;
    uint32_t door_observed_at = 0;
    // TODO support GNSS/GPS intrgation into EMS PCB OR allow remote config os site when staged, geo coordinates of the site 
    // Cached GPS data - typically static unless a moving platform -maybe someday
    float latitude_deg = 0.0;      // GPS latitude (decimal degrees)
    float longitude_deg = 0.0;     // GPS longitude in decimal degrees
    float altitude_m = 0.0;        // Altitude in meters above sea level
    char location_text[50] = "North_Pole";  // default EMS for Santa Claus toy factory energy controller HO HO HO
    char feeder_id[16] = "";
    // Internal cache timestamps
    unsigned long last_modbus_update_ms = 0;
    unsigned long last_gpio_update_ms = 0;

    // Door open timing
    unsigned long door_open_start_ms = 0;
    unsigned long door_open_duration_ms = 0;

    // GPIO and Modbus settings
    int door_switch_gpio = -1;  // to be set externally

    // Clear cached values
    void clear() {
        timestamp_ms = 0;
        last_seen_at = 0;
        temperature_observed_at = 0;
        humidity_observed_at = 0;
        door_observed_at = 0;
        temperature_C = 0.0;   // NOTE a Loose contactor not at torque at 30 amp can get to 70C or more , fire an alert if cabinet , dynamically reduce current of supply points
        humidity_percent = 0.0;   // Constant high humidity can expose metal contacts to corrosion speeding contact resistance and temps over time
        door_open = false;// fire a tamper alarm and possibly isolate for lifesafety
        door_open_start_ms = 0;    
        door_open_duration_ms = 0;
        timestamp_ms = 0;
        latitude_deg = 0.0;  //geo  location expected to be set at installation via a Installer smartphone activation app. 
                            // alternative is if a mobile appliance minigrid/trailer then advise that a EMS expansion slot stack module built that has radio module with GPS 
        longitude_deg = 0.0;
        altitude_m = 0.0;
        strncpy(location_text, "Unknown Location", sizeof(location_text));
        feeder_id[0] = '\0';
        last_modbus_update_ms = 0;
        last_gpio_update_ms = 0;

    }
    // friendly location info
    void setLocationText(const char* loc) {
        strncpy(location_text, loc, sizeof(location_text) - 1);
        location_text[sizeof(location_text) - 1] = '\0';
    }

    void setFeederId(const char* id) {
        strncpy(feeder_id, id, sizeof(feeder_id) - 1);
        feeder_id[sizeof(feeder_id) - 1] = '\0';
    }

    // JSON export for MQTT
    void toJson(JsonDocument& doc) const {
        doc["model_id"] = model_id;
        doc["length"] = length;
        doc["location_text"] = location_text;
        doc["feeder_id"] = feeder_id;
        doc["latitude_deg"] = latitude_deg;
        doc["longitude_deg"] = longitude_deg;
        doc["altitude_m"] = altitude_m;
        doc["temperature_C"] = temperature_C;
        doc["humidity_percent"] = humidity_percent;
        doc["door_open"] = door_open;
        doc["door_open_duration_ms"] = door_open_duration_ms;
        doc["timestamp_ms"] = timestamp_ms;
        doc["last_seen_at"] = last_seen_at;
        doc["temperature_observed_at"] = temperature_observed_at;
        doc["humidity_observed_at"] = humidity_observed_at;
        doc["door_observed_at"] = door_observed_at;
        doc["last_modbus_update_ms"] = last_modbus_update_ms;
        doc["last_gpio_update_ms"] = last_gpio_update_ms;

    }

    // Print debug info
    void print(Stream& stream = Serial) const {
        stream.println(F("EMS Environmental Conditions"));
        stream.print(F("Location Text: ")); stream.println(location_text);
        stream.print(F("Feeder ID: ")); stream.println(feeder_id[0] ? feeder_id : "(unconfigured)");
        stream.print(F("Latitude (deg): ")); stream.println(latitude_deg);
        stream.print(F("Longitude (deg): ")); stream.println(longitude_deg);
        stream.print(F("Altitude (m): ")); stream.println(altitude_m);
        stream.print(F("Temperature (C): ")); stream.println(temperature_C);
        stream.print(F("Humidity (%): ")); stream.println(humidity_percent);
        stream.print(F("Door Open: ")); stream.println(door_open ? "YES" : "NO");
        stream.print(F("Door Open Duration (ms): ")); stream.println(door_open_duration_ms);
        stream.print(F("Timestamp (ms): ")); stream.println(timestamp_ms);
        stream.print(F("Last Modbus Update (ms): ")); stream.println(last_modbus_update_ms);
        stream.print(F("Last GPIO Update (ms): ")); stream.println(last_gpio_update_ms);
    }

    // Capture via GPIO tamper switch
    void readDoorState() {
        if (door_switch_gpio >= 0) {
            pinMode(door_switch_gpio, INPUT_PULLDOWN);
            bool current_state = digitalRead(door_switch_gpio);

            if (current_state && !door_open) {
                // Transition from closed to open
                door_open_start_ms = millis();
            } else if (!current_state && door_open) {
                // Transition from open to closed
                door_open_duration_ms = millis() - door_open_start_ms;
                door_open_start_ms = 0;
            }

            door_open = current_state;
            last_gpio_update_ms = millis();
            timestamp_ms = millis();
            door_observed_at = utc_now();
            if (door_observed_at != 0) last_seen_at = door_observed_at;
        }
    }

    void updateModbusSensor(float temperature, float humidity) {
        temperature_C = temperature;
        humidity_percent = humidity;
        last_modbus_update_ms = millis();
        timestamp_ms = last_modbus_update_ms;
        const uint32_t observed_at = utc_now();
        temperature_observed_at = observed_at;
        humidity_observed_at = observed_at;
        if (observed_at != 0) last_seen_at = observed_at;
    }

    // Capture via Modbus node 99 (mocked for now)
    void readModbusSensor() {
        // TODO: replace with actual Modbus client logic
        temperature_C = 25.2;
        humidity_percent = 48.7;
        last_modbus_update_ms = millis();
        timestamp_ms = millis();
        // Example coordinates for Bank & Hunt Club, Ottawa, ON
        latitude_deg = 45.3540;
        longitude_deg = -75.6470;
        altitude_m = 75.0;  // Approximate elevation in meters for the area
        setLocationText("NESL Ottawa Lab, Ontario, Canada");
        // Example coordinates for REI Cameroon Head Office, Bamenda
        //latitude_deg = 5.9597;
        //longitude_deg = 10.14597;
        //altitude_m = 1280.0; // Approximate elevation in meters
        //setLocationText("REI HQ, Bamenda, Cameroon");
        // Example coordinates for 400 Sierra Point Pkwy, Brisbane / South San Francisco, CA
        //latitude_deg = 37.6712;
        //longitude_deg = -122.3830;
        //altitude_m = 10.0;  // Approximate elevation in meters
        //setLocationText("NESL Boat Energy lab, Brisbane, California");
        timestamp_ms = millis();
    
    }   
};

extern EMS_ENV_Model ems_env_cache;

#endif // EMS_ENV_MODEL_H
