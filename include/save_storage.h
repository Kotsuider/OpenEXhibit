#pragma once
#include <cstdint>
#include <string>
#include <vector>
namespace OpenEXhibit {
// Recoverable snapshot/index transaction, optionally including a system register
// file (autosave ring cursor), with permanent backups and atomic replacement.
bool recoverSaveTransaction(const std::string& folder,std::string& error);
bool commitSaveFiles(const std::string& folder,const std::string& snapshotName,
    const std::vector<uint8_t>& snapshot,const std::string& indexName,
    const std::vector<uint8_t>& index,std::string& error,
    const std::string& systemName = {}, const std::vector<uint8_t>& system = {});
std::vector<uint8_t> readSaveBytes(const std::string& path);
std::string saveTextToUtf8(const std::string& bytes);
std::string saveTextToCp932(const std::string& utf8);
uint32_t currentSaveTimeKey();
bool commitSaveIndex(const std::string& folder,const std::string& name,const std::vector<uint8_t>& bytes,std::string& error);
}
