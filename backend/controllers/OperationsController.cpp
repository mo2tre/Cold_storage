#include "controllers/OperationsController.h"

#include <drogon/drogon.h>

#include <functional>

#include "services/AuthService.h"
#include "services/OperationsService.h"
#include "services/ServiceCommon.h"
#include "utils/ApiResponse.h"

namespace controllers
{
namespace
{
using Callback = std::function<void(const drogon::HttpResponsePtr&)>;
}

void registerOperationsRoutes()
{
    // Temperatures: POST (temperature.write), GET for a room (inventory.read)
    drogon::app().registerHandler(
        "/api/v1/temperature-logs",
        [](const drogon::HttpRequestPtr& req, Callback&& callback) {
            Callback cb = std::move(callback);
            services::AuthService::authorize(
                req, "temperature.write",
                [req, cb](const services::AuthUser& u) { services::OperationsService::addTemperature(req, u.id, cb); },
                cb);
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/v1/cold-rooms/{id}/temperature-logs",
        [](const drogon::HttpRequestPtr& req, Callback&& callback, std::string id) {
            Callback cb = std::move(callback);
            uint64_t roomId = 0;
            if (!services::common::parseId(id, roomId))
            {
                cb(api::badRequest("Cold room id must be a positive integer"));
                return;
            }
            services::AuthService::authorize(
                req, "inventory.read",
                [req, cb, roomId](const services::AuthUser&) {
                    services::OperationsService::listTemperatures(req, roomId, cb);
                },
                cb);
        },
        {drogon::Get});

    // Inspections: POST (inspections.write), GET for a room (inventory.read)
    drogon::app().registerHandler(
        "/api/v1/inspections",
        [](const drogon::HttpRequestPtr& req, Callback&& callback) {
            Callback cb = std::move(callback);
            services::AuthService::authorize(
                req, "inspections.write",
                [req, cb](const services::AuthUser& u) { services::OperationsService::addInspection(req, u.id, cb); },
                cb);
        },
        {drogon::Post});

    drogon::app().registerHandler(
        "/api/v1/cold-rooms/{id}/inspections",
        [](const drogon::HttpRequestPtr& req, Callback&& callback, std::string id) {
            Callback cb = std::move(callback);
            uint64_t roomId = 0;
            if (!services::common::parseId(id, roomId))
            {
                cb(api::badRequest("Cold room id must be a positive integer"));
                return;
            }
            services::AuthService::authorize(
                req, "inventory.read",
                [req, cb, roomId](const services::AuthUser&) {
                    services::OperationsService::listInspections(req, roomId, cb);
                },
                cb);
        },
        {drogon::Get});

    drogon::app().registerHandler(
        "/api/v1/cold-rooms/{id}/storage-alerts",
        [](const drogon::HttpRequestPtr& req, Callback&& callback, std::string id) {
            Callback cb = std::move(callback);
            uint64_t roomId = 0;
            if (!services::common::parseId(id, roomId))
            {
                cb(api::badRequest("Cold room id must be a positive integer"));
                return;
            }
            services::AuthService::authorize(
                req, "inventory.read",
                [cb, roomId](const services::AuthUser&) { services::OperationsService::storageAlerts(roomId, cb); },
                cb);
        },
        {drogon::Get});

    // Damaged-stock cases: list/open (inventory.read / inspections.write)
    drogon::app().registerHandler(
        "/api/v1/damaged-stock-cases",
        [](const drogon::HttpRequestPtr& req, Callback&& callback) {
            Callback cb = std::move(callback);
            const bool isPost = req->method() == drogon::Post;
            services::AuthService::authorize(
                req, isPost ? "inspections.write" : "inventory.read",
                [req, cb, isPost](const services::AuthUser& u) {
                    if (isPost)
                        services::OperationsService::openCase(req, u.id, cb);
                    else
                        services::OperationsService::listCases(req, cb);
                },
                cb);
        },
        {drogon::Get, drogon::Post});

    drogon::app().registerHandler(
        "/api/v1/damaged-stock-cases/{id}",
        [](const drogon::HttpRequestPtr& req, Callback&& callback, std::string id) {
            Callback cb = std::move(callback);
            uint64_t caseId = 0;
            if (!services::common::parseId(id, caseId))
            {
                cb(api::badRequest("Case id must be a positive integer"));
                return;
            }
            services::AuthService::authorize(
                req, "inventory.read",
                [cb, caseId](const services::AuthUser&) { services::OperationsService::getCase(caseId, cb); }, cb);
        },
        {drogon::Get});

    // Disposition: releases the goods with full payment (exits.write)
    drogon::app().registerHandler(
        "/api/v1/damaged-stock-cases/{id}/disposition",
        [](const drogon::HttpRequestPtr& req, Callback&& callback, std::string id) {
            Callback cb = std::move(callback);
            uint64_t caseId = 0;
            if (!services::common::parseId(id, caseId))
            {
                cb(api::badRequest("Case id must be a positive integer"));
                return;
            }
            services::AuthService::authorize(
                req, "exits.write",
                [req, cb, caseId](const services::AuthUser& u) {
                    services::OperationsService::disposition(caseId, req, u.id, cb);
                },
                cb);
        },
        {drogon::Post});

    // Quarantine status of a room: PUT (rooms.write). The room must hold no stock.
    drogon::app().registerHandler(
        "/api/v1/cold-rooms/{id}/quarantine",
        [](const drogon::HttpRequestPtr& req, Callback&& callback, std::string id) {
            Callback cb = std::move(callback);
            uint64_t roomId = 0;
            if (!services::common::parseId(id, roomId))
            {
                cb(api::badRequest("Cold room id must be a positive integer"));
                return;
            }
            services::AuthService::authorize(
                req, "rooms.write",
                [req, cb, roomId](const services::AuthUser&) {
                    services::OperationsService::setQuarantine(roomId, req, cb);
                },
                cb);
        },
        {drogon::Put});
}
}  // namespace controllers
