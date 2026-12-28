#include "crusader/PasswordEntry.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <optional>
#include <utility>

#include <sodium.h>

namespace crusader {

namespace {

using std::chrono::sys_seconds;

sys_seconds currentTime() {
  return std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
}

std::string formatTimestamp(sys_seconds time) {
  const auto days = std::chrono::floor<std::chrono::days>(time);
  const std::chrono::year_month_day date(days);
  const std::chrono::hh_mm_ss clock(time - days);
  char buf[64];
  std::snprintf(buf, sizeof(buf), "%04d-%02u-%02uT%02d:%02d:%02dZ", static_cast<int>(date.year()),
                static_cast<unsigned>(date.month()), static_cast<unsigned>(date.day()),
                static_cast<int>(clock.hours().count()), static_cast<int>(clock.minutes().count()),
                static_cast<int>(clock.seconds().count()));
  return buf;
}

std::optional<sys_seconds> parseTimestamp(const std::string& text) {
  int year = 0, hour = 0, minute = 0, second = 0;
  unsigned month = 0, day = 0;
  if (std::sscanf(text.c_str(), "%4d-%2u-%2uT%2d:%2d:%2dZ", &year, &month, &day, &hour, &minute,
                  &second) != 6) {
    return std::nullopt;
  }
  const std::chrono::year_month_day date{std::chrono::year(year), std::chrono::month(month),
                                         std::chrono::day(day)};
  if (!date.ok()) return std::nullopt;
  return std::chrono::sys_days(date) + std::chrono::hours(hour) + std::chrono::minutes(minute) +
         std::chrono::seconds(second);
}

}  // namespace

void to_json(nlohmann::json& j, const EntryVersion& version) {
  j = nlohmann::json{
      {"name", version.name},         {"username", version.username},
      {"password", version.password}, {"url", version.url},
      {"notes", version.notes},       {"updatedAt", version.updatedAt},
  };
}

void from_json(const nlohmann::json& j, EntryVersion& version) {
  j.at("name").get_to(version.name);
  j.at("username").get_to(version.username);
  j.at("password").get_to(version.password);
  j.at("url").get_to(version.url);
  j.at("notes").get_to(version.notes);
  j.at("updatedAt").get_to(version.updatedAt);
}

void to_json(nlohmann::json& j, const PasswordEntry& entry) {
  to_json(j, static_cast<const EntryVersion&>(entry));
  j["id"] = entry.id;
  j["createdAt"] = entry.createdAt;
  j["deleted"] = entry.deleted;
  j["history"] = entry.history;
}

void from_json(const nlohmann::json& j, PasswordEntry& entry) {
  from_json(j, static_cast<EntryVersion&>(entry));
  j.at("id").get_to(entry.id);
  j.at("createdAt").get_to(entry.createdAt);
  // Las bovedas de formato 1 no tienen estos dos.
  entry.deleted = j.value("deleted", false);
  entry.history = j.value("history", std::vector<EntryVersion>{});
}

std::string generateEntryId() {
  unsigned char raw[16];
  randombytes_buf(raw, sizeof(raw));
  char hex[sizeof(raw) * 2 + 1];
  sodium_bin2hex(hex, sizeof(hex), raw, sizeof(raw));
  return std::string(hex);
}

std::string currentTimestamp() { return formatTimestamp(currentTime()); }

PasswordEntry makeEntry(std::string name, std::string username, std::string password,
                         std::string url, std::string notes) {
  PasswordEntry entry;
  entry.id = generateEntryId();
  entry.name = std::move(name);
  entry.username = std::move(username);
  entry.password = std::move(password);
  entry.url = std::move(url);
  entry.notes = std::move(notes);
  entry.createdAt = currentTimestamp();
  entry.updatedAt = entry.createdAt;
  return entry;
}

void touch(PasswordEntry& entry) {
  sys_seconds next = currentTime();
  if (auto previous = parseTimestamp(entry.updatedAt)) {
    next = std::max(next, *previous + std::chrono::seconds(1));
  }
  entry.updatedAt = formatTimestamp(next);
}

void reviseEntry(PasswordEntry& entry, EntryVersion content) {
  EntryVersion& current = entry;
  content.updatedAt = current.updatedAt;
  if (content == current) return;

  entry.history.insert(entry.history.begin(), current);
  if (entry.history.size() > kMaxHistory) entry.history.resize(kMaxHistory);
  current = std::move(content);
  touch(entry);
}

void markDeleted(PasswordEntry& entry) {
  EntryVersion blank;
  blank.updatedAt = entry.updatedAt;
  static_cast<EntryVersion&>(entry) = std::move(blank);
  entry.history.clear();
  entry.deleted = true;
  touch(entry);
}

}  // namespace crusader
