#include "crusader/PasswordEntry.hpp"

#include <algorithm>
#include <ctime>
#include <utility>

#include <sodium.h>

namespace crusader {

namespace {

std::string formatTimestamp(std::time_t time) {
  std::tm utc{};
  gmtime_r(&time, &utc);
  char buf[32];
  std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &utc);
  return std::string(buf);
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

std::string currentTimestamp() { return formatTimestamp(std::time(nullptr)); }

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
  std::time_t next = std::time(nullptr);
  std::tm previous{};
  if (strptime(entry.updatedAt.c_str(), "%Y-%m-%dT%H:%M:%SZ", &previous) != nullptr) {
    next = std::max(next, timegm(&previous) + 1);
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
