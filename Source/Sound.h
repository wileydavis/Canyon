#pragma once
// CANYON, the app - sets of sounds: a folder of up to eight files, one to a voice (which file goes to which voice
// is app/Samples.h's rule: a voice's name in the file's name, else in order).
#include <string>
#include <vector>

namespace canyon {
class Engine;
// Lay a folder's sounds on the strips. live: Canyon is playing. Returns how many voices got one; lines say which.
// bodies (if given): for each voice the body the set was saved with (BodyAlt), or -1 where it does not say.
int loadSet(Engine&, const std::string& dir, double fs, std::vector<std::string>& lines, bool live, std::vector<int>* bodies = nullptr);
// Lay one sound file on one voice's strip. Returns nothing if it went on, or why it did not; line says what went where.
std::string loadOne(Engine&, int voice, const std::string& path, double fs, bool live, std::string& line);
// Can this file be laid on a strip at all (by its name)?
bool soundFile(const std::string& fileName);
// Write what is on the eight strips into a folder as a set. Returns how many files were written.
int saveSet(const Engine&, const std::string& dir, double fs, std::vector<std::string>& lines);
} // namespace canyon
