#include "crusader/VaultMerge.hpp"

#include <algorithm>
#include <map>
#include <string>
#include <tuple>

namespace crusader {

namespace {

// La fecha decide; el resto solo desempata siempre igual en todas partes.
auto orderKey(const EntryVersion& v) {
  return std::tie(v.updatedAt, v.name, v.username, v.password, v.url, v.notes);
}

bool isNewer(const EntryVersion& a, const EntryVersion& b) { return orderKey(a) > orderKey(b); }

bool wins(const PasswordEntry& a, const PasswordEntry& b) {
  if (a.updatedAt == b.updatedAt && a.deleted != b.deleted) return a.deleted;
  return isNewer(a, b);
}

PasswordEntry mergeEntry(const PasswordEntry& a, const PasswordEntry& b) {
  const PasswordEntry& winner = wins(a, b) ? a : b;
  const PasswordEntry& loser = &winner == &a ? b : a;
  PasswordEntry merged = winner;
  merged.createdAt = std::min(a.createdAt, b.createdAt);
  if (merged.deleted) return merged;

  auto& history = merged.history;
  history.insert(history.end(), loser.history.begin(), loser.history.end());
  if (!loser.deleted) history.push_back(loser);
  std::sort(history.begin(), history.end(), isNewer);
  history.erase(std::unique(history.begin(), history.end()), history.end());
  std::erase(history, static_cast<const EntryVersion&>(merged));
  if (history.size() > kMaxHistory) history.resize(kMaxHistory);
  return merged;
}

}  // namespace

std::vector<PasswordEntry> mergeEntries(const std::vector<PasswordEntry>& a,
                                        const std::vector<PasswordEntry>& b) {
  std::map<std::string, PasswordEntry> byId;
  for (const auto* side : {&a, &b}) {
    for (const PasswordEntry& entry : *side) {
      auto [it, inserted] = byId.try_emplace(entry.id, entry);
      if (!inserted) it->second = mergeEntry(it->second, entry);
    }
  }

  std::vector<PasswordEntry> merged;
  merged.reserve(byId.size());
  for (auto& [id, entry] : byId) merged.push_back(std::move(entry));
  std::sort(merged.begin(), merged.end(), [](const PasswordEntry& x, const PasswordEntry& y) {
    return std::tie(x.createdAt, x.id) < std::tie(y.createdAt, y.id);
  });
  return merged;
}

}  // namespace crusader
