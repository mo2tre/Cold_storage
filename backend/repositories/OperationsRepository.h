#pragma once

#include <json/json.h>

#include <cstdint>
#include <functional>
#include <optional>

#include "dto/OperationsDto.h"
#include "repositories/RepoError.h"

namespace repositories
{
class OperationsRepository
{
  public:
    // One reading per room per local day; out-of-range is computed from the room limits.
    static void addTemperature(const dto::TemperatureInput& in, uint64_t userId, std::function<void(Json::Value)> onOk,
                               ErrorCb onErr);
    static void listTemperatures(uint64_t roomId, uint64_t limit, std::function<void(Json::Value)> onOk,
                                 ErrorCb onErr);

    static void addInspection(const dto::InspectionInput& in, uint64_t userId, std::function<void(Json::Value)> onOk,
                              ErrorCb onErr);
    static void listInspections(uint64_t roomId, uint64_t limit, std::function<void(Json::Value)> onOk,
                                ErrorCb onErr);

    // Lots in the room stored longer than their product's max_storage_days, plus the latest temperature.
    static void storageAlerts(uint64_t roomId, std::function<void(Json::Value)> onOk, ErrorCb onErr);

    // One transaction: moves the damaged quantity from the source room to the quarantine room and opens the case.
    static void openCase(const dto::DamagedCaseInput& in, uint64_t userId, std::function<void(Json::Value)> onOk,
                         ErrorCb onErr);
    static void listCases(bool openOnly, std::function<void(Json::Value)> onOk, ErrorCb onErr);
    static void getCase(uint64_t caseId, std::function<void(std::optional<Json::Value>)> onOk, ErrorCb onErr);

    // Releases the whole case through the normal exit (full payment, invoice, closes the case).
    static void disposition(uint64_t caseId, const dto::DispositionInput& in, uint64_t userId,
                            std::function<void(Json::Value)> onOk, ErrorCb onErr);
    // Marks or unmarks a room as quarantine. Refused while the room still holds stock.
    static void setQuarantine(uint64_t roomId, bool isQuarantine, std::function<void(Json::Value)> onOk,
                              ErrorCb onErr);
};
}  // namespace repositories
