#pragma once
#include <string>

// One candidate produced by the engine for the current pinyin input.
struct Candidate {
    std::wstring word;
    int consume = 0;  // how many letters of the input are consumed when committing
    int weight = 0;
    int kind = 0;     // 0 = exact full input (also abbreviation), 1 = word pinyin starts with input,
                      // 2 = shorter prefix (rest stays in composition), 3 = literal typed letters (English fallback, not learned)
};