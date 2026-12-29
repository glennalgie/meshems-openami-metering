#pragma once

#include <map>
#include <ArduinoJson.h>
#include <limits>
#include <cmath>

struct Stats {
  float min = std::numeric_limits<float>::max();
  float max = std::numeric_limits<float>::lowest();
  float sum = 0;
  float sumSq = 0;
  int count = 0;

  void add(float val);
  float mean() const;
  float variance() const;
  void reset();
};

class DTMPowerCache {
public:
  void init();
  void addSamples(const std::map<String, String>& raw);
  JsonDocument buildJson();
  void resetStats();

  const std::map<String, Stats>& getStats() const { return statsMap; }
  const std::map<String, float>& getTotals() const { return totalizers; }

private:
  std::map<String, Stats> statsMap;
  // TODO (28 Dec 2026): totalizers today is a raw cumulative cache of
  // whatever the source meter/register reports (e.g. DDS238's
  // rTOTAL_ENERGY/rIMPORT_ENERGY_LOW/rEXPORT_ENERGY_LOW, modbus_dds238.cpp) -
  // cumulative since that meter's own last internal reset/power-cycle, not
  // bounded to a calendar month. No monthly rollover/reset exists anywhere
  // in this repo, and no persisted snapshot survives a reboot mid-month.
  // Same gap found independently on the sibling DTM-EMS product line. Add a
  // real calendar-month accumulator (track month-start baseline, persist it
  // across reboots, compute this-month-so-far as current-baseline) before
  // anything downstream (billing, PAYGO topup, tenant invoicing) assumes
  // this map already behaves that way.
  std::map<String, float> totalizers;
};