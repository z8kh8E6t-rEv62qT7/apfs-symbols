#include "probe_internal.h"

namespace apfs_poc::probe_internal {

auto run_unlock_live_probe(FrameworkSession const &session,
                           UnlockApiKind api_kind,
                           std::string const &device_name,
                           std::string const &password_literal) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::VolumeUnlockLiveProbe);
    root["target_api"] = unlock_api_name(api_kind);
    root["device"] = device_name;
    root["password_literal"] = password_literal;
    root["password_length"] = static_cast<long long>(password_literal.size());
    root["abi_hypothesis"] = unlock_live_hypothesis_json(api_kind);
    root["matrix_shape"] = "focused dual-path: (bsd_name | device_path) x listed_uuid_bytes x (uuid_identifier | record_blob)";
    root["assumption"] = "live probe follows the slurpAPFSMeta callsite and keeps options=null";
    root["safety_boundary"] =
        "isolated subprocess probes using a real password literal, discovered unlock-record UUID candidates, and retrieved record blobs";
    root["cases"] = JsonValue::array();

    std::vector<UnlockRecordCandidate> listed_candidates;
    root["unlock_record_candidate_discovery"] = discover_unlock_record_candidates(session, device_name, listed_candidates);
    if (listed_candidates.empty()) {
        root["status"] = "blocked";
        root["error"] = "no unlock-record UUID candidates were discovered";
        return result;
    }

    JsonValue first_variants = make_first_argument_variants(device_name);
    JsonValue focused_first_variants = JsonValue::array();
    for (JsonValue const &variant : first_variants.as_array()) {
        auto const &variant_object = variant.as_object();
        std::string const first_kind = variant_object.at("kind").string_or();
        if (first_kind == "bsd_name" || first_kind == "device_path") {
            focused_first_variants.as_array().push_back(variant);
        }
    }
    root["first_argument_variants"] = focused_first_variants;

    for (JsonValue const &variant : focused_first_variants.as_array()) {
        auto const &variant_object = variant.as_object();
        if (variant_object.find("unavailable") != variant_object.end() &&
            variant_object.at("unavailable").bool_or(false)) {
            continue;
        }

        for (UnlockRecordCandidate const &candidate : listed_candidates) {
            root["cases"].as_array().push_back(run_unlock_probe_subprocess(
                session,
                ApfsApiScenario::VolumeUnlockLiveProbe,
                api_kind,
                device_name,
                variant_object.at("kind").string_or(),
                variant_object.at("value").string_or(),
                candidate.kind,
                candidate,
                std::nullopt,
                password_literal,
                UnlockPassphraseKind::PasswordLiteralCfData,
                UnlockOptionsKind::Null));

            JsonValue retrieval = retrieve_unlock_record_blob_for_candidate(
                session,
                device_name,
                variant_object.at("kind").string_or(),
                variant_object.at("value").string_or(),
                candidate);
            JsonValue record_blob_case = JsonValue::object();
            auto &record_blob_object = record_blob_case.as_object();
            record_blob_object["unlock_delivery_mode"] = "record_blob";
            record_blob_object["retrieval"] = retrieval;
            record_blob_object["first_arg_kind"] = variant_object.at("kind").string_or();
            record_blob_object["first_arg_value"] = variant_object.at("value").string_or();
            record_blob_object["unlock_record_description"] = candidate.description;
            record_blob_object["unlock_record_kind"] = unlock_record_kind_name(UnlockRecordKind::RetrievedUnlockRecordBlob);
            if (retrieval.as_object().at("status").string_or() == "ok") {
                RetrievedUnlockRecordBlob blob;
                for (JsonValue const &byte : retrieval.as_object().at("blob_bytes").as_array()) {
                    blob.bytes.push_back(static_cast<std::uint8_t>(byte.int_or()));
                }
                blob.classification = retrieval.as_object().at("blob_classification");
                blob.source_output_kind = retrieval.as_object().at("selected_output_kind").string_or();
                record_blob_case = run_unlock_probe_subprocess(
                    session,
                    ApfsApiScenario::VolumeUnlockLiveProbe,
                    api_kind,
                    device_name,
                    variant_object.at("kind").string_or(),
                    variant_object.at("value").string_or(),
                    UnlockRecordKind::RetrievedUnlockRecordBlob,
                    candidate,
                    blob,
                    password_literal,
                    UnlockPassphraseKind::PasswordLiteralCfData,
                    UnlockOptionsKind::Null);
                record_blob_case.as_object()["unlock_delivery_mode"] = "record_blob";
                record_blob_case.as_object()["retrieval"] = retrieval;
            } else {
                record_blob_object["status"] = "blocked";
                record_blob_object["error"] = "record blob retrieval failed";
            }
            root["cases"].as_array().push_back(std::move(record_blob_case));
        }
    }

    bool any_ok = false;
    bool any_error = false;
    bool any_crash = false;
    JsonValue return_code_summary = JsonValue::array();
    for (JsonValue const &case_result : root["cases"].as_array()) {
        auto const &case_object = case_result.as_object();
        std::string const status = case_object.at("status").string_or();
        if (status == "ok") {
            any_ok = true;
        } else if (status == "error") {
            any_error = true;
        } else if (status == "crashed") {
            any_crash = true;
        }

        JsonValue item = JsonValue::object();
        item.as_object()["status"] = status;
        if (case_object.find("first_arg_kind") != case_object.end()) {
            item.as_object()["first_arg_kind"] = case_object.at("first_arg_kind");
        }
        if (case_object.find("unlock_delivery_mode") != case_object.end()) {
            item.as_object()["unlock_delivery_mode"] = case_object.at("unlock_delivery_mode");
        }
        item.as_object()["passphrase_kind"] = "password_literal_cfdata";
        item.as_object()["options_kind"] = "null";
        if (case_object.find("unlock_record_description") != case_object.end()) {
            item.as_object()["unlock_record_description"] = case_object.at("unlock_record_description");
        }
        if (case_object.find("unlock_record_uuid_string") != case_object.end()) {
            item.as_object()["unlock_record_uuid_string"] = case_object.at("unlock_record_uuid_string");
        }
        if (case_object.find("retrieval") != case_object.end()) {
            auto const &retrieval = case_object.at("retrieval").as_object();
            item.as_object()["retrieval_status"] = retrieval.at("status");
            if (retrieval.find("selected_output_kind") != retrieval.end()) {
                item.as_object()["retrieval_output_kind"] = retrieval.at("selected_output_kind");
            }
        }
        if (case_object.find("return_code") != case_object.end()) {
            item.as_object()["return_code"] = case_object.at("return_code");
        }
        if (case_object.find("result") != case_object.end()) {
            auto const &result_object = case_object.at("result").as_object();
            if (result_object.find("error_string") != result_object.end()) {
                item.as_object()["error_string"] = result_object.at("error_string");
            }
        }
        if (case_object.find("signal_name") != case_object.end()) {
            item.as_object()["signal_name"] = case_object.at("signal_name");
        }
        return_code_summary.as_array().push_back(std::move(item));
    }

    root["status"] = any_ok ? "ok" : ((any_error || any_crash) ? "error" : "blocked");
    root["summary"] = any_ok
        ? "at least one focused dual-path live unlock probe returned success"
        : "focused dual-path live unlock probes returned errors or crashes, but no success";
    root["return_code_summary"] = std::move(return_code_summary);
    return result;
}


}  // namespace apfs_poc::probe_internal
