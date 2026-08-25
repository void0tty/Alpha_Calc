#pragma once
#include <Arduino.h>
#include <vector>

struct HistoryItem {
    String query;
    String answer;
};

class HistoryManager {
public:
    bool begin();
    void add(const String& query, const String& answer);
    void clear();
    const std::vector<HistoryItem>& items() const { return items_; }

private:
    std::vector<HistoryItem> items_;
    bool load();
    bool save() const;
};
