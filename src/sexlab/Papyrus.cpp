#include "sexlab/Papyrus.h"

#include "sexlab/Calm.h"
#include "sexlab/Requests.h"
#include "sexlab/Registry.h"
#include "sexlab/Scenes.h"
#include "sexlab/Actors.h"
#include "sexlab/Threads.h"
#include "sexlab/Translation.h"

namespace Papyrus
{
    namespace
    {
        using RE::BSScript::TypeInfo;
        using RawType = TypeInfo::RawType;
        constexpr auto kClass = "SexLabInterface";

        std::string Lower(std::string_view a_str)
        {
            std::string out{ a_str };
            for (auto& c : out) {
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
            return out;
        }

        class ProxyFunction : public RE::BSScript::NF_util::NativeFunctionBase
        {
        public:
            using IdFn = std::function<std::int32_t(const RE::BSScript::StackFrame&, std::uint32_t)>;

            ProxyFunction(const char* a_name, std::vector<std::pair<const char*, RawType>> a_params,
                RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> a_animType, IdFn a_id) :
                NativeFunctionBase(a_name, kClass, true, static_cast<std::uint16_t>(a_params.size())),
                _animType(std::move(a_animType)),
                _id(std::move(a_id))
            {
                for (std::size_t i = 0; i < a_params.size(); ++i) {
                    _descTable.entries[i].first = a_params[i].first;
                    _descTable.entries[i].second.SetType(a_params[i].second);
                }
                _retType = static_cast<RawType>(reinterpret_cast<std::size_t>(_animType.get()));
            }

            bool HasStub() const override { return true; }

            bool MarshallAndDispatch(RE::BSScript::Variable&, RE::BSScript::Internal::VirtualMachine& a_vm, RE::VMStackID,
                RE::BSScript::Variable& a_result, const RE::BSScript::StackFrame& a_frame) const override
            {
                const auto id = _id(a_frame, a_frame.GetPageForFrame());
                RE::BSTSmartPointer<RE::BSScript::Object> object;
                if (id == 0 || !a_vm.CreateObject("sslBaseAnimation", object) || !object) {
                    a_result.SetNone();
                    return true;
                }
                if (auto* property = object->GetProperty("RequestID")) {
                    property->SetSInt(id);
                }
                a_result.SetObject(object);
                return true;
            }

        private:
            RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> _animType;
            IdFn _id;
        };

        class NamedObjectFunction : public RE::BSScript::NF_util::NativeFunctionBase
        {
        public:
            NamedObjectFunction(const char* a_name, const char* a_type, RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> a_objType) :
                NativeFunctionBase(a_name, kClass, true, 1),
                _type(a_type),
                _objType(std::move(a_objType))
            {
                _descTable.entries[0].first = "ObjectName";
                _descTable.entries[0].second.SetType(RawType::kString);
                _retType = static_cast<RawType>(reinterpret_cast<std::size_t>(_objType.get()));
            }

            bool HasStub() const override { return true; }

            bool MarshallAndDispatch(RE::BSScript::Variable&, RE::BSScript::Internal::VirtualMachine& a_vm, RE::VMStackID,
                RE::BSScript::Variable& a_result, const RE::BSScript::StackFrame& a_frame) const override
            {
                const std::string name{ a_frame.GetStackFrameVariable(0, a_frame.GetPageForFrame()).GetString() };
                RE::BSTSmartPointer<RE::BSScript::Object> object;
                if (name.empty() || !a_vm.CreateObject(_type, object) || !object) {
                    a_result.SetNone();
                    return true;
                }
                if (auto* property = object->GetProperty("FUName")) {
                    property->SetString(name);
                }
                a_result.SetObject(object);
                return true;
            }

        private:
            const char* _type;
            RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> _objType;
        };

        std::vector<std::string> VoiceSetNames(RE::StaticFunctionTag*)
        {
            std::vector<std::string> out;
            std::error_code ec;
            for (std::filesystem::directory_iterator it{ "Data\\SKSE\\Plugins\\OStim\\voice sets", ec }, end; !ec && it != end; it.increment(ec)) {
                if (it->is_regular_file() && Lower(it->path().extension().string()) == ".json") {
                    out.push_back(it->path().stem().string());
                }
            }
            std::sort(out.begin(), out.end());
            return out;
        }

        RE::BSFaceGenAnimationData* Face(RE::Actor* a_actor)
        {
            return a_actor ? a_actor->GetFaceGenAnimationData() : nullptr;
        }

        void FaceSetPhoneme(RE::StaticFunctionTag*, RE::Actor* a_actor, std::int32_t a_id, float a_value)
        {
            if (auto* face = Face(a_actor); face && a_id >= 0) {
                RE::BSSpinLockGuard guard(face->lock);
                if (static_cast<std::uint32_t>(a_id) < face->phenomeKeyFrame.count) {
                    face->phenomeKeyFrame.SetValue(a_id, std::clamp(a_value, 0.0f, 1.0f));
                }
            }
        }

        void FaceSetModifier(RE::StaticFunctionTag*, RE::Actor* a_actor, std::int32_t a_id, float a_value)
        {
            if (auto* face = Face(a_actor); face && a_id >= 0) {
                RE::BSSpinLockGuard guard(face->lock);
                if (static_cast<std::uint32_t>(a_id) < face->modifierKeyFrame.count) {
                    face->modifierKeyFrame.SetValue(a_id, std::clamp(a_value, 0.0f, 1.0f));
                }
            }
        }

        void FaceSetExpression(RE::StaticFunctionTag*, RE::Actor* a_actor, std::int32_t a_id, float a_value)
        {
            if (auto* face = Face(a_actor)) {
                RE::BSSpinLockGuard guard(face->lock);
                if (a_id < 0 || a_value <= 0.0f) {
                    face->ClearExpressionOverride();
                } else {
                    face->SetExpressionOverride(static_cast<std::uint32_t>(a_id), std::clamp(a_value, 0.0f, 1.0f));
                }
            }
        }

        float FaceGetPhoneme(RE::StaticFunctionTag*, RE::Actor* a_actor, std::int32_t a_id)
        {
            auto* face = Face(a_actor);
            if (!face || a_id < 0) {
                return 0.0f;
            }
            RE::BSSpinLockGuard guard(face->lock);
            return static_cast<std::uint32_t>(a_id) < face->phenomeKeyFrame.count ? face->phenomeKeyFrame.values[a_id] : 0.0f;
        }

        float FaceGetModifier(RE::StaticFunctionTag*, RE::Actor* a_actor, std::int32_t a_id)
        {
            auto* face = Face(a_actor);
            if (!face || a_id < 0) {
                return 0.0f;
            }
            RE::BSSpinLockGuard guard(face->lock);
            return static_cast<std::uint32_t>(a_id) < face->modifierKeyFrame.count ? face->modifierKeyFrame.values[a_id] : 0.0f;
        }

        float FaceGetExpression(RE::StaticFunctionTag*, RE::Actor* a_actor, bool a_getId)
        {
            auto* face = Face(a_actor);
            if (!face) {
                return 0.0f;
            }
            RE::BSSpinLockGuard guard(face->lock);
            // CommonLibSSE-NG exposes the expression keyframe data, but not GetActiveExpression().
            // Match the native OStim/SexLab-compatible approach: the first expression with a positive weight is active.
            const auto& expressions = face->expressionKeyFrame;
            for (std::uint32_t id = 0; expressions.values && id < expressions.count; ++id) {
                const auto value = expressions.values[id];
                if (value > 0.0f) {
                    return a_getId ? static_cast<float>(id) : value;
                }
            }
            return a_getId ? -1.0f : 0.0f;
        }

        void FaceClear(RE::StaticFunctionTag*, RE::Actor* a_actor, bool a_phonemes, bool a_modifiers, bool a_expression)
        {
            auto* face = Face(a_actor);
            if (!face) {
                return;
            }
            RE::BSSpinLockGuard guard(face->lock);
            if (a_expression) {
                face->ClearExpressionOverride();
            }
            for (std::uint32_t i = 0; a_phonemes && i < face->phenomeKeyFrame.count; ++i) {
                face->phenomeKeyFrame.SetValue(i, 0.0f);
            }
            for (std::uint32_t i = 0; a_modifiers && i < face->modifierKeyFrame.count; ++i) {
                face->modifierKeyFrame.SetValue(i, 0.0f);
            }
        }

        std::int32_t ThreadProxyId(std::int32_t a_tid)
        {
            const auto serial = Threads::GetSerial(a_tid);
            return serial > 0 ? -serial : 0;
        }

        std::optional<Scenes::Scene> ProxySceneData(std::int32_t a_id)
        {
            if (a_id > 0) {
                const auto request = Requests::Get(a_id);
                return request && !request->scene.empty() ? Scenes::Get(request->scene) : std::nullopt;
            }
            if (a_id < 0) {
                const auto tid = Threads::FindBySerial(-a_id);
                return tid >= 0 ? Scenes::Get(Threads::GetScene(tid)) : std::nullopt;
            }
            return std::nullopt;
        }

        Scenes::Filter MakeFilter(std::int32_t a_count, std::string_view a_tags, std::string_view a_suppress, bool a_requireAll)
        {
            const auto request = Requests::Parse(a_count, a_tags, a_suppress, a_requireAll);
            Scenes::Filter filter;
            filter.actorCount = a_count;
            filter.suppress = request.suppress;
            filter.optional = request.optional;
            if (a_requireAll) {
                filter.required = request.tags;
            } else {
                filter.optional.insert(filter.optional.end(), request.tags.begin(), request.tags.end());
            }
            return filter;
        }

        std::int32_t SceneGender(const Scenes::Position& a_pos)
        {
            const bool female = a_pos.sex == "female";
            return a_pos.raceKey.empty() ? (female ? 1 : 0) : (female ? 3 : 2);
        }

        std::int32_t SceneSex(const Scenes::Position& a_pos)
        {
            if (!a_pos.raceKey.empty()) {
                return a_pos.sex == "female" ? 4 : 3;
            }
            if (a_pos.sex == "female") {
                return 1;
            }
            return a_pos.sex == "futa" || a_pos.sex == "herm" ? 2 : 0;
        }

        std::vector<std::string> ProxyTagList(std::int32_t a_id)
        {
            if (const auto scene = ProxySceneData(a_id); scene && a_id > 0) {
                return scene->slTags;
            }
            if (a_id > 0) {
                const auto request = Requests::Get(a_id);
                return request ? request->tags : std::vector<std::string>{};
            }
            if (a_id < 0) {
                const auto tid = Threads::FindBySerial(-a_id);
                return tid >= 0 ? Threads::GetTags(tid) : std::vector<std::string>{};
            }
            return {};
        }

        bool Contains(const std::vector<std::string>& a_tags, std::string_view a_tag)
        {
            const auto wanted = Lower(a_tag);
            return std::any_of(a_tags.begin(), a_tags.end(), [&](const std::string& t) { return Lower(t) == wanted; });
        }

        std::vector<std::string> SceneQuery(RE::StaticFunctionTag*, std::int32_t a_request, bool a_hasVictim)
        {
            const auto request = Requests::Get(a_request).value_or(Requests::Request{});
            std::vector<std::string> out;
            for (const auto& q : Translation::BuildQueries(request, a_hasVictim)) {
                out.push_back(q.anySceneTag);
                out.push_back(q.allSceneTags);
                out.push_back(q.sceneTagBlacklist);
                out.push_back(q.anyActionType);
                out.push_back(q.allActionTypes);
                out.push_back(q.actionBlacklistTypes);
            }
            return out;
        }

        std::int32_t StartThread(RE::StaticFunctionTag*, std::vector<RE::Actor*> a_positions, std::vector<RE::Actor*> a_actors, RE::Actor* a_victim, RE::BSFixedString a_scene, bool a_allowBed, RE::BSFixedString a_hooks, std::int32_t a_request, std::int32_t a_reserved)
        {
            std::erase(a_positions, nullptr);
            std::erase(a_actors, nullptr);
            return Threads::Start(a_positions, a_actors, a_victim, a_scene.c_str(), a_allowBed, a_hooks.c_str(), a_request, a_reserved);
        }

        std::int32_t CalmBegin(RE::StaticFunctionTag*, std::vector<RE::Actor*> a_positions)
        {
            std::erase(a_positions, nullptr);
            return Calm::Begin(a_positions);
        }
        void CalmBind(RE::StaticFunctionTag*, std::int32_t a_id, std::int32_t a_tid) { Calm::Bind(a_id, a_tid); }

        std::int32_t ReserveThread(RE::StaticFunctionTag*, float a_timeout) { return Threads::Reserve(a_timeout); }
        void ReleaseThread(RE::StaticFunctionTag*, std::int32_t a_tid) { Threads::Release(a_tid); }
        std::int32_t BuilderAddActor(RE::StaticFunctionTag*, std::int32_t a_tid, RE::Actor* a_actor, bool a_victim) { return Threads::BuilderAddActor(a_tid, a_actor, a_victim); }
        void BuilderSetRequest(RE::StaticFunctionTag*, std::int32_t a_tid, std::int32_t a_request, bool a_onlyIfUnset) { Threads::BuilderSetRequest(a_tid, a_request, a_onlyIfUnset); }
        void BuilderAddHooks(RE::StaticFunctionTag*, std::int32_t a_tid, RE::BSFixedString a_hooks) { Threads::BuilderAddHooks(a_tid, a_hooks.c_str()); }
        void BuilderSetAllowBed(RE::StaticFunctionTag*, std::int32_t a_tid, bool a_allow) { Threads::BuilderSetAllowBed(a_tid, a_allow); }
        void BuilderReset(RE::StaticFunctionTag*, std::int32_t a_tid) { Threads::BuilderReset(a_tid); }
        std::vector<RE::Actor*> BuilderActors(RE::StaticFunctionTag*, std::int32_t a_tid) { return Threads::GetBuilder(a_tid).actors; }
        RE::Actor* BuilderVictim(RE::StaticFunctionTag*, std::int32_t a_tid) { return Threads::GetBuilder(a_tid).victim; }
        std::int32_t BuilderRequest(RE::StaticFunctionTag*, std::int32_t a_tid) { return Threads::GetBuilder(a_tid).request; }
        bool BuilderAllowBed(RE::StaticFunctionTag*, std::int32_t a_tid) { return Threads::GetBuilder(a_tid).allowBed; }
        RE::BSFixedString BuilderHooks(RE::StaticFunctionTag*, std::int32_t a_tid) { return Threads::GetBuilder(a_tid).hooks; }

        std::vector<RE::Actor*> ThreadActors(RE::StaticFunctionTag*, std::int32_t a_tid) { return Threads::GetActors(a_tid); }
        RE::Actor* ThreadVictim(RE::StaticFunctionTag*, std::int32_t a_tid) { return Threads::GetVictim(a_tid); }

        std::vector<RE::Actor*> ThreadVictims(RE::StaticFunctionTag*, std::int32_t a_tid)
        {
            auto* victim = Threads::GetVictim(a_tid);
            return victim ? std::vector<RE::Actor*>{ victim } : std::vector<RE::Actor*>{};
        }

        std::vector<std::string> ThreadHooks(RE::StaticFunctionTag*, std::int32_t a_tid) { return Threads::GetHooks(a_tid); }
        bool ThreadHasPlayer(RE::StaticFunctionTag*, std::int32_t a_tid) { return Threads::HasPlayer(a_tid); }
        bool ThreadIsAggressive(RE::StaticFunctionTag*, std::int32_t a_tid) { return Threads::IsAggressive(a_tid); }
        bool ThreadHasContext(RE::StaticFunctionTag*, std::int32_t a_tid, RE::BSFixedString a_context) { return Threads::HasContext(a_tid, a_context.c_str()); }
        RE::BSFixedString ThreadScene(RE::StaticFunctionTag*, std::int32_t a_tid) { return Threads::GetScene(a_tid); }
        std::vector<std::string> ThreadTags(RE::StaticFunctionTag*, std::int32_t a_tid) { return Threads::GetTags(a_tid); }
        bool ThreadHasTag(RE::StaticFunctionTag*, std::int32_t a_tid, RE::BSFixedString a_tag) { return Contains(Threads::GetTags(a_tid), a_tag.c_str()); }
        RE::TESQuest* ThreadQuest(RE::StaticFunctionTag*, std::int32_t a_tid) { return Threads::GetQuest(a_tid); }
        std::int32_t ThreadIdOf(RE::StaticFunctionTag*, RE::TESQuest* a_quest) { return Threads::IdOf(a_quest); }
        bool IsActorActive(RE::StaticFunctionTag*, RE::Actor* a_actor) { return Threads::IsActorActive(a_actor); }

        RE::BSFixedString ProxyName(RE::StaticFunctionTag*, std::int32_t a_id)
        {
            if (const auto scene = ProxySceneData(a_id)) {
                return scene->name;
            }
            if (a_id < 0) {
                const auto tid = Threads::FindBySerial(-a_id);
                return tid >= 0 ? Threads::GetScene(tid) : std::string{};
            }
            std::string name;
            for (const auto& tag : ProxyTagList(a_id)) {
                if (!name.empty()) {
                    name += ',';
                }
                name += tag;
            }
            return name;
        }

        std::vector<std::string> ProxyTags(RE::StaticFunctionTag*, std::int32_t a_id) { return ProxyTagList(a_id); }
        bool ProxyHasTag(RE::StaticFunctionTag*, std::int32_t a_id, RE::BSFixedString a_tag)
        {
            if (const auto scene = ProxySceneData(a_id); scene && a_id > 0) {
                return Scenes::HasTag(*scene, a_tag.c_str());
            }
            return Contains(ProxyTagList(a_id), a_tag.c_str());
        }

        RE::BSFixedString ProxyScene(RE::StaticFunctionTag*, std::int32_t a_id)
        {
            if (a_id < 0) {
                const auto tid = Threads::FindBySerial(-a_id);
                return tid >= 0 ? Threads::GetScene(tid) : std::string{};
            }
            const auto request = Requests::Get(a_id);
            return request ? request->scene : std::string{};
        }

        std::int32_t ProxyActorCount(RE::StaticFunctionTag*, std::int32_t a_id)
        {
            if (const auto scene = ProxySceneData(a_id)) {
                return static_cast<std::int32_t>(scene->positions.size());
            }
            if (a_id < 0) {
                const auto tid = Threads::FindBySerial(-a_id);
                return tid >= 0 ? static_cast<std::int32_t>(Threads::GetActors(tid).size()) : 0;
            }
            const auto request = Requests::Get(a_id);
            return request ? request->actorCount : 0;
        }

        std::int32_t ProxyGender(RE::StaticFunctionTag*, std::int32_t a_id, std::int32_t a_position)
        {
            if (const auto scene = ProxySceneData(a_id); scene && a_position >= 0 && a_position < static_cast<std::int32_t>(scene->positions.size())) {
                return SceneGender(scene->positions[a_position]);
            }
            if (a_id < 0) {
                const auto tid = Threads::FindBySerial(-a_id);
                const auto actors = tid >= 0 ? Threads::GetActors(tid) : std::vector<RE::Actor*>{};
                return a_position >= 0 && a_position < static_cast<std::int32_t>(actors.size()) ? Actors::Gender(actors[a_position]) : -1;
            }
            return -1;
        }

        RE::BSFixedString ProxyRaceKey(RE::StaticFunctionTag*, std::int32_t a_id, std::int32_t a_position)
        {
            if (const auto scene = ProxySceneData(a_id); scene && a_position >= 0 && a_position < static_cast<std::int32_t>(scene->positions.size())) {
                return scene->positions[a_position].raceKey;
            }
            return std::string{};
        }

        std::vector<std::string> SceneIds(RE::StaticFunctionTag*, std::int32_t a_count, std::string a_tags, std::string a_suppress, bool a_requireAll, std::string a_raceKey, std::int32_t a_males, std::int32_t a_females, std::int32_t a_creatures, std::int32_t a_limit)
        {
            auto filter = MakeFilter(a_count, a_tags, a_suppress, a_requireAll);
            filter.raceKey = a_raceKey;
            filter.males = a_males;
            filter.females = a_females;
            filter.creatures = a_creatures;
            return Scenes::Query(filter, static_cast<std::size_t>((std::max)(a_limit, 0)));
        }

        std::int32_t SceneCount(RE::StaticFunctionTag*, std::int32_t a_count, std::string a_tags, std::string a_suppress, bool a_requireAll, std::string a_raceKey, std::int32_t a_creatures)
        {
            auto filter = MakeFilter(a_count, a_tags, a_suppress, a_requireAll);
            filter.raceKey = a_raceKey;
            filter.creatures = a_creatures;
            return static_cast<std::int32_t>(Scenes::Count(filter));
        }

        std::vector<std::string> SceneAllTags(RE::StaticFunctionTag*, std::int32_t a_count, bool a_creatures, bool a_humans) { return Scenes::AllTags(a_count, a_creatures, a_humans); }
        RE::BSFixedString SceneByName(RE::StaticFunctionTag*, std::string a_name) { return Scenes::FindByName(a_name); }
        bool SceneExists(RE::StaticFunctionTag*, std::string a_id) { return Scenes::Get(a_id).has_value(); }
        bool ScenesReady(RE::StaticFunctionTag*) { return Scenes::Ready(); }

        RE::BSFixedString SceneName(RE::StaticFunctionTag*, std::string a_id)
        {
            const auto scene = Scenes::Get(a_id);
            return scene ? scene->name : std::string{};
        }

        std::vector<std::string> SceneTags(RE::StaticFunctionTag*, std::string a_id)
        {
            const auto scene = Scenes::Get(a_id);
            if (!scene) {
                return {};
            }
            auto out = scene->slTags;
            out.insert(out.end(), scene->tags.begin(), scene->tags.end());
            return out;
        }

        bool SceneHasTag(RE::StaticFunctionTag*, std::string a_id, std::string a_tag)
        {
            const auto scene = Scenes::Get(a_id);
            return scene && Scenes::HasTag(*scene, a_tag);
        }

        std::int32_t SceneActorCount(RE::StaticFunctionTag*, std::string a_id)
        {
            const auto scene = Scenes::Get(a_id);
            return scene ? static_cast<std::int32_t>(scene->positions.size()) : 0;
        }

        std::int32_t ScenePositionSex(RE::StaticFunctionTag*, std::string a_id, std::int32_t a_position)
        {
            const auto scene = Scenes::Get(a_id);
            return scene && a_position >= 0 && a_position < static_cast<std::int32_t>(scene->positions.size()) ? SceneSex(scene->positions[a_position]) : -1;
        }

        RE::BSFixedString ScenePositionRaceKey(RE::StaticFunctionTag*, std::string a_id, std::int32_t a_position)
        {
            const auto scene = Scenes::Get(a_id);
            return scene && a_position >= 0 && a_position < static_cast<std::int32_t>(scene->positions.size()) ? scene->positions[a_position].raceKey : std::string{};
        }

        std::vector<std::string> ScenePositionTags(RE::StaticFunctionTag*, std::string a_id, std::int32_t a_position)
        {
            const auto scene = Scenes::Get(a_id);
            return scene && a_position >= 0 && a_position < static_cast<std::int32_t>(scene->positions.size()) ? scene->positions[a_position].tags : std::vector<std::string>{};
        }

        RE::BSFixedString SceneFurniture(RE::StaticFunctionTag*, std::string a_id)
        {
            const auto scene = Scenes::Get(a_id);
            return scene ? scene->furniture : std::string{};
        }

        bool SceneEnabled(RE::StaticFunctionTag*, std::string a_id)
        {
            const auto scene = Scenes::Get(a_id);
            return scene && scene->enabled;
        }

        void SetSceneEnabled(RE::StaticFunctionTag*, std::string a_id, bool a_enabled) { Scenes::SetEnabled(a_id, a_enabled); }
        RE::BSFixedString LowerCase(RE::StaticFunctionTag*, std::string a_text) { return Scenes::Lower(a_text); }
        bool ContainsText(RE::StaticFunctionTag*, std::string a_text, std::string a_part) { return Scenes::Lower(a_text).find(Scenes::Lower(a_part)) != std::string::npos; }
        bool StartsWithText(RE::StaticFunctionTag*, std::string a_text, std::string a_part) { return Scenes::Lower(a_text).starts_with(Scenes::Lower(a_part)); }
        std::vector<std::string> ScenesForActors(RE::StaticFunctionTag*, std::vector<std::string> a_ids, std::vector<RE::Actor*> a_actors)
        {
            std::erase(a_actors, nullptr);
            std::int32_t males = 0, females = 0, futas = 0;
            std::vector<std::string> creatureKeys;
            for (auto* actor : a_actors) {
                const auto sex = Actors::Sex(actor);
                if (sex >= 3) {
                    creatureKeys.push_back(Scenes::Lower(Actors::GetRaceKey(actor->GetRace())));
                } else if (sex == 2) {
                    ++futas;
                } else if (sex == 1) {
                    ++females;
                } else {
                    ++males;
                }
            }
            std::sort(creatureKeys.begin(), creatureKeys.end());
            std::vector<std::string> out;
            for (const auto& id : a_ids) {
                const auto scene = Scenes::Get(id);
                if (!scene) {
                    out.push_back(id);
                    continue;
                }
                if (scene->positions.size() != a_actors.size()) {
                    continue;
                }
                std::int32_t wantMale = 0, wantFemale = 0;
                std::vector<std::string> wantKeys;
                for (const auto& pos : scene->positions) {
                    if (!pos.raceKey.empty()) {
                        wantKeys.push_back(Scenes::Lower(pos.raceKey));
                    } else if (pos.sex == "female") {
                        ++wantFemale;
                    } else {
                        ++wantMale;
                    }
                }
                std::sort(wantKeys.begin(), wantKeys.end());
                const auto extraMale = wantMale - males;
                const auto extraFemale = wantFemale - females;
                if (wantKeys != creatureKeys || extraMale < 0 || extraFemale < 0 || extraMale + extraFemale != futas) {
                    continue;
                }
                out.push_back(id);
            }
            return out;
        }

        std::int32_t SceneTotal(RE::StaticFunctionTag*) { return static_cast<std::int32_t>(Scenes::Total()); }
        RE::BSFixedString SceneIdAt(RE::StaticFunctionTag*, std::int32_t a_index) { return a_index < 0 ? std::string{} : Scenes::IdAt(static_cast<std::size_t>(a_index)); }
        std::int32_t SceneIndexOf(RE::StaticFunctionTag*, std::string a_id) { return Scenes::IndexOf(a_id); }
        RE::TESRace* RaceByEditorID(RE::StaticFunctionTag*, std::string a_id) { return RE::TESForm::LookupByEditorID<RE::TESRace>(a_id); }
        RE::BSFixedString RaceEditorID(RE::StaticFunctionTag*, RE::TESRace* a_race) { return a_race ? std::string{ a_race->GetFormEditorID() } : std::string{}; }
        std::vector<std::string> AllRaceKeys(RE::StaticFunctionTag*) { return Translation::AllRaceKeys(); }
        std::vector<RE::TESRace*> RacesForKey(RE::StaticFunctionTag*, std::string a_key) { return Actors::RacesForKey(a_key); }
        void AddRaceKey(RE::StaticFunctionTag*, RE::TESRace* a_race, std::string a_key) { Actors::AddRaceKey(a_race, a_key); }

        std::int32_t ProxyThread(std::int32_t a_id)
        {
            return a_id < 0 ? Threads::FindBySerial(-a_id) : -1;
        }

        std::int32_t ThreadStage(RE::StaticFunctionTag*, std::int32_t a_tid) { return Threads::GetStage(a_tid); }
        std::int32_t ThreadStageCount(RE::StaticFunctionTag*, std::int32_t a_tid) { return Threads::GetStageCount(a_tid); }
        std::int32_t ThreadCum(RE::StaticFunctionTag*, std::int32_t a_tid, std::int32_t a_position) { return Threads::GetCumId(a_tid, a_position); }

        std::int32_t ProxyStageCount(RE::StaticFunctionTag*, std::int32_t a_id)
        {
            const auto tid = ProxyThread(a_id);
            return tid >= 0 ? Threads::GetStageCount(tid) : 1;
        }

        std::int32_t ProxyCum(RE::StaticFunctionTag*, std::int32_t a_id, std::int32_t a_position)
        {
            const auto tid = ProxyThread(a_id);
            return tid >= 0 ? Threads::GetCumId(tid, a_position) : -1;
        }

        std::int32_t OrgasmCount(RE::StaticFunctionTag*, std::int32_t a_tid, RE::Actor* a_actor) { return Threads::GetOrgasmCount(a_tid, a_actor); }
        void SetOrgasmCount(RE::StaticFunctionTag*, std::int32_t a_tid, RE::Actor* a_actor, std::int32_t a_count) { Threads::SetOrgasmCount(a_tid, a_actor, a_count); }
        std::int32_t AggressorOrgasms(RE::StaticFunctionTag*, std::int32_t a_tid, bool a_max) { return Threads::GetAggressorOrgasms(a_tid, a_max); }
        void SetAggressorOrgasms(RE::StaticFunctionTag*, std::int32_t a_tid, bool a_max, std::int32_t a_value) { Threads::SetAggressorOrgasms(a_tid, a_max, a_value); }

        std::int32_t Gender(RE::StaticFunctionTag*, RE::Actor* a_actor) { return Actors::Gender(a_actor); }
        std::int32_t ThreadOfActor(RE::StaticFunctionTag*, RE::Actor* a_actor) { return Threads::FindByActor(a_actor); }
        bool ThreadBusy(RE::StaticFunctionTag*, std::int32_t a_tid) { return Threads::IsBusy(a_tid); }
        bool ThreadRunning(RE::StaticFunctionTag*, std::int32_t a_tid) { return Threads::IsRunning(a_tid); }
        std::int32_t ThreadRequest(RE::StaticFunctionTag*, std::int32_t a_tid) { return Threads::GetRequest(a_tid); }
        std::int32_t ThreadOStimId(RE::StaticFunctionTag*, std::int32_t a_tid) { return Threads::GetOStimId(a_tid); }
        std::vector<RE::Actor*> ThreadOStimActors(RE::StaticFunctionTag*, std::int32_t a_tid) { return Threads::GetOStimActors(a_tid); }
        RE::BSFixedString RaceKey(RE::StaticFunctionTag*, RE::TESRace* a_race) { return Actors::GetRaceKey(a_race); }

        std::vector<RE::Actor*> FindActors(RE::StaticFunctionTag*, RE::TESObjectREFR* a_center, float a_radius, std::int32_t a_gender, std::vector<RE::Actor*> a_ignore, RE::BSFixedString a_raceKey, RE::TESFaction* a_faction, bool a_hasFaction, std::int32_t a_slotMask, bool a_hasWornForm)
        {
            Actors::Filter filter;
            filter.center = a_center;
            filter.radius = a_radius;
            filter.gender = a_gender;
            filter.ignore = std::move(a_ignore);
            filter.raceKey = a_raceKey.c_str();
            filter.faction = a_faction;
            filter.hasFaction = a_hasFaction;
            filter.slotMask = static_cast<std::uint32_t>(a_slotMask);
            filter.hasWornForm = a_hasWornForm;
            return Actors::Find(filter);
        }

        std::vector<RE::Actor*> ActorArray(RE::StaticFunctionTag*, RE::Actor* a1, RE::Actor* a2, RE::Actor* a3, RE::Actor* a4, RE::Actor* a5)
        {
            std::vector<RE::Actor*> out;
            for (auto* a : { a1, a2, a3, a4, a5 }) {
                if (a && std::find(out.begin(), out.end(), a) == out.end()) {
                    out.push_back(a);
                }
            }
            return out;
        }

        std::vector<RE::Actor*> Without(RE::StaticFunctionTag*, std::vector<RE::Actor*> a_actors, RE::Actor* a_actor)
        {
            std::erase(a_actors, a_actor);
            std::erase(a_actors, nullptr);
            return a_actors;
        }
    }

    namespace
    {
        void ThreadSetVar(RE::StaticFunctionTag*, std::int32_t a_tid, std::string a_key, std::string a_value)
        {
            Threads::SetVar(a_tid, a_key, a_value);
        }

        std::string ThreadGetVar(RE::StaticFunctionTag*, std::int32_t a_tid, std::string a_key)
        {
            return Threads::GetVar(a_tid, a_key);
        }

        std::vector<std::int32_t> ThreadInteractions(RE::StaticFunctionTag*, std::int32_t a_tid, RE::Actor* a_actor)
        {
            return Threads::Interactions(a_tid, a_actor);
        }

        void BuilderSetVictim(RE::StaticFunctionTag*, std::int32_t a_tid, RE::Actor* a_actor)
        {
            Threads::BuilderSetVictim(a_tid, a_actor);
        }

        void RemoveHooks(RE::StaticFunctionTag*, std::int32_t a_tid, std::string a_hooks)
        {
            Threads::RemoveHooks(a_tid, a_hooks);
        }

        void TrackForm(RE::StaticFunctionTag*, RE::TESForm* a_form, std::string a_callback, bool a_track)
        {
            Registry::Track(a_form, a_callback, a_track);
        }

        std::vector<std::string> TrackedCallbacks(RE::StaticFunctionTag*, RE::Actor* a_actor)
        {
            return Registry::Callbacks(a_actor);
        }

        bool IsTracked(RE::StaticFunctionTag*, RE::Actor* a_actor)
        {
            return Registry::IsTracked(a_actor);
        }

        void RegisterHook(RE::StaticFunctionTag*, RE::BGSRefAlias* a_alias, bool a_register)
        {
            Registry::SetHook(a_alias, a_register);
        }

        std::vector<RE::BGSRefAlias*> RegisteredHooks(RE::StaticFunctionTag*)
        {
            return Registry::Hooks();
        }

        std::string FurnitureType(RE::StaticFunctionTag*, RE::TESObjectREFR* a_ref)
        {
            return Threads::FurnitureType(a_ref);
        }

        bool FurnitureIsA(RE::StaticFunctionTag*, RE::TESObjectREFR* a_ref, std::string a_type)
        {
            return Threads::FurnitureIsA(a_ref, a_type);
        }

        std::vector<RE::TESObjectREFR*> FindFurniture(RE::StaticFunctionTag*, RE::TESObjectREFR* a_center, float a_radius, float a_radiusZ, std::string a_type)
        {
            std::vector<std::pair<float, RE::TESObjectREFR*>> found;
            auto* tes = RE::TES::GetSingleton();
            if (!a_center || !tes) {
                return {};
            }
            const auto origin = a_center->GetPosition();
            tes->ForEachReferenceInRange(a_center, a_radius, [&](RE::TESObjectREFR* a_ref) {
                if (a_ref && a_ref->GetBaseObject() && a_ref->GetBaseObject()->Is(RE::FormType::Furniture) && !a_ref->IsDisabled()) {
                    const auto pos = a_ref->GetPosition();
                    if ((a_radiusZ <= 0.0f || std::abs(pos.z - origin.z) <= a_radiusZ) && Threads::FurnitureIsA(a_ref, a_type)) {
                        found.emplace_back(pos.GetDistance(origin), a_ref);
                    }
                }
                return RE::BSContainer::ForEachResult::kContinue;
            });
            std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
            std::vector<RE::TESObjectREFR*> out;
            for (const auto& [distance, ref] : found) {
                out.push_back(ref);
            }
            return out;
        }

        std::int32_t ActorSex(RE::StaticFunctionTag*, RE::Actor* a_actor)
        {
            return Actors::Sex(a_actor);
        }

        std::int32_t ValidateActor(RE::StaticFunctionTag*, RE::Actor* a_actor)
        {
            return Actors::Validate(a_actor);
        }

        void SetForcedSex(RE::StaticFunctionTag*, RE::Actor* a_actor, std::int32_t a_sex)
        {
            Registry::SetForcedSex(a_actor, a_sex);
        }

        std::int32_t GetForcedSex(RE::StaticFunctionTag*, RE::Actor* a_actor)
        {
            return Registry::GetForcedSex(a_actor);
        }

        void SetStripFlag(RE::StaticFunctionTag*, RE::TESForm* a_form, std::int32_t a_flag)
        {
            Registry::SetStripFlag(a_form, a_flag);
        }

        std::int32_t GetStripFlag(RE::StaticFunctionTag*, RE::TESForm* a_form)
        {
            return Registry::GetStripFlag(a_form);
        }

        void ClearStripFlags(RE::StaticFunctionTag*)
        {
            Registry::ClearStripFlags();
        }

        void SetFormValue(RE::StaticFunctionTag*, RE::TESForm* a_form, std::string a_key, std::string a_value)
        {
            Registry::SetValue(a_form, a_key, a_value);
        }

        std::string GetFormValue(RE::StaticFunctionTag*, RE::TESForm* a_form, std::string a_key)
        {
            return Registry::GetValue(a_form, a_key);
        }

        std::vector<std::string> GetFormKeys(RE::StaticFunctionTag*, RE::TESForm* a_form, std::string a_prefix)
        {
            return Registry::GetKeys(a_form, a_prefix);
        }

        std::vector<RE::Actor*> ActorsWithValue(RE::StaticFunctionTag*, std::string a_key)
        {
            return Registry::FormsWithKey(a_key);
        }

        void ClearFormValues(RE::StaticFunctionTag*, RE::TESForm* a_form, std::string a_prefix)
        {
            Registry::ClearValues(a_form, a_prefix);
        }

        bool IsValidActor(RE::StaticFunctionTag*, RE::Actor* a_actor)
        {
            return Actors::CanAnimate(a_actor);
        }

        std::vector<RE::Actor*> ActorsOfSize(RE::StaticFunctionTag*, std::int32_t a_size)
        {
            return std::vector<RE::Actor*>(static_cast<std::size_t>(std::clamp(a_size, 0, 128)), nullptr);
        }

        void PrintConsole(RE::StaticFunctionTag*, std::string a_text)
        {
            if (auto* console = RE::ConsoleLog::GetSingleton()) {
                console->Print("%s", a_text.c_str());
            }
        }

        bool IsGodMode(RE::StaticFunctionTag*)
        {
            return RE::PlayerCharacter::IsGodMode();
        }

        bool InFreeCamera(RE::StaticFunctionTag*)
        {
            auto* camera = RE::PlayerCamera::GetSingleton();
            return camera && camera->IsInFreeCameraMode();
        }

        void SetFreeCamera(RE::StaticFunctionTag*, bool a_enable)
        {
            auto* camera = RE::PlayerCamera::GetSingleton();
            if (camera && camera->IsInFreeCameraMode() != a_enable) {
                camera->ToggleFreeCameraMode(false);
            }
        }
    }

    bool Register(RE::BSScript::IVirtualMachine* a_vm)
    {
        RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> animType;
        if (a_vm->GetScriptObjectType("sslBaseAnimation", animType) && animType) {
            a_vm->BindNativeMethod(new ProxyFunction("MakeRequest",
                { { "ActorCount", RawType::kInt }, { "Tags", RawType::kString }, { "TagSuppress", RawType::kString }, { "RequireAll", RawType::kBool } },
                animType,
                [](const RE::BSScript::StackFrame& a_frame, std::uint32_t a_page) {
                    return Requests::Add(Requests::Parse(
                        a_frame.GetStackFrameVariable(0, a_page).GetSInt(),
                        a_frame.GetStackFrameVariable(1, a_page).GetString(),
                        a_frame.GetStackFrameVariable(2, a_page).GetString(),
                        a_frame.GetStackFrameVariable(3, a_page).GetBool()));
                }));
            a_vm->BindNativeMethod(new ProxyFunction("MakeSceneProxy",
                { { "SceneID", RawType::kString }, { "Tags", RawType::kString }, { "TagSuppress", RawType::kString }, { "RequireAll", RawType::kBool } },
                animType,
                [](const RE::BSScript::StackFrame& a_frame, std::uint32_t a_page) {
                    const std::string id = Scenes::Lower(a_frame.GetStackFrameVariable(0, a_page).GetString());
                    const auto scene = Scenes::Get(id);
                    if (!scene) {
                        return 0;
                    }
                    auto request = Requests::Parse(static_cast<std::int32_t>(scene->positions.size()),
                        a_frame.GetStackFrameVariable(1, a_page).GetString(),
                        a_frame.GetStackFrameVariable(2, a_page).GetString(),
                        a_frame.GetStackFrameVariable(3, a_page).GetBool());
                    request.scene = id;
                    return Requests::Add(std::move(request));
                }));
            a_vm->BindNativeMethod(new ProxyFunction("ThreadAnimation",
                { { "ThreadID", RawType::kInt } },
                animType,
                [](const RE::BSScript::StackFrame& a_frame, std::uint32_t a_page) {
                    return ThreadProxyId(a_frame.GetStackFrameVariable(0, a_page).GetSInt());
                }));
        } else {
            logger::error("Papyrus: sslBaseAnimation type not available; proxies not bound");
        }
        RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> voiceType;
        if (a_vm->GetScriptObjectType("sslBaseVoice", voiceType) && voiceType) {
            a_vm->BindNativeMethod(new NamedObjectFunction("MakeVoice", "sslBaseVoice", voiceType));
        }
        RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> expressionType;
        if (a_vm->GetScriptObjectType("sslBaseExpression", expressionType) && expressionType) {
            a_vm->BindNativeMethod(new NamedObjectFunction("MakeExpression", "sslBaseExpression", expressionType));
        }
        a_vm->RegisterFunction("VoiceSetNames", kClass, VoiceSetNames);
        a_vm->RegisterFunction("FaceSetPhoneme", kClass, FaceSetPhoneme);
        a_vm->RegisterFunction("FaceSetModifier", kClass, FaceSetModifier);
        a_vm->RegisterFunction("FaceSetExpression", kClass, FaceSetExpression);
        a_vm->RegisterFunction("FaceGetPhoneme", kClass, FaceGetPhoneme);
        a_vm->RegisterFunction("FaceGetModifier", kClass, FaceGetModifier);
        a_vm->RegisterFunction("FaceGetExpression", kClass, FaceGetExpression);
        a_vm->RegisterFunction("FaceClear", kClass, FaceClear);
        a_vm->RegisterFunction("SceneQuery", kClass, SceneQuery);
        a_vm->RegisterFunction("StartThread", kClass, StartThread);
        a_vm->RegisterFunction("CalmBegin", kClass, CalmBegin);
        a_vm->RegisterFunction("CalmBind", kClass, CalmBind);
        a_vm->RegisterFunction("ThreadOfActor", kClass, ThreadOfActor);
        a_vm->RegisterFunction("ThreadBusy", kClass, ThreadBusy);
        a_vm->RegisterFunction("ThreadRunning", kClass, ThreadRunning);
        a_vm->RegisterFunction("ThreadRequest", kClass, ThreadRequest);
        a_vm->RegisterFunction("ThreadOStimId", kClass, ThreadOStimId);
        a_vm->RegisterFunction("ThreadOStimActors", kClass, ThreadOStimActors);
        a_vm->RegisterFunction("RaceKey", kClass, RaceKey);
        a_vm->RegisterFunction("FindActors", kClass, FindActors);
        a_vm->RegisterFunction("ReserveThread", kClass, ReserveThread);
        a_vm->RegisterFunction("ReleaseThread", kClass, ReleaseThread);
        a_vm->RegisterFunction("BuilderAddActor", kClass, BuilderAddActor);
        a_vm->RegisterFunction("BuilderSetRequest", kClass, BuilderSetRequest);
        a_vm->RegisterFunction("BuilderAddHooks", kClass, BuilderAddHooks);
        a_vm->RegisterFunction("BuilderSetAllowBed", kClass, BuilderSetAllowBed);
        a_vm->RegisterFunction("BuilderReset", kClass, BuilderReset);
        a_vm->RegisterFunction("BuilderActors", kClass, BuilderActors);
        a_vm->RegisterFunction("BuilderVictim", kClass, BuilderVictim);
        a_vm->RegisterFunction("BuilderRequest", kClass, BuilderRequest);
        a_vm->RegisterFunction("BuilderAllowBed", kClass, BuilderAllowBed);
        a_vm->RegisterFunction("BuilderHooks", kClass, BuilderHooks);
        a_vm->RegisterFunction("ThreadActors", kClass, ThreadActors);
        a_vm->RegisterFunction("ThreadVictim", kClass, ThreadVictim);
        a_vm->RegisterFunction("ThreadVictims", kClass, ThreadVictims);
        a_vm->RegisterFunction("ThreadHooks", kClass, ThreadHooks);
        a_vm->RegisterFunction("ThreadHasPlayer", kClass, ThreadHasPlayer);
        a_vm->RegisterFunction("ThreadIsAggressive", kClass, ThreadIsAggressive);
        a_vm->RegisterFunction("ThreadHasContext", kClass, ThreadHasContext);
        a_vm->RegisterFunction("ThreadScene", kClass, ThreadScene);
        a_vm->RegisterFunction("ThreadTags", kClass, ThreadTags);
        a_vm->RegisterFunction("ThreadHasTag", kClass, ThreadHasTag);
        a_vm->RegisterFunction("ThreadQuest", kClass, ThreadQuest);
        a_vm->RegisterFunction("ThreadIdOf", kClass, ThreadIdOf);
        a_vm->RegisterFunction("IsActorActive", kClass, IsActorActive);
        a_vm->RegisterFunction("ProxyName", kClass, ProxyName);
        a_vm->RegisterFunction("ProxyScene", kClass, ProxyScene);
        a_vm->RegisterFunction("ProxyActorCount", kClass, ProxyActorCount);
        a_vm->RegisterFunction("ProxyGender", kClass, ProxyGender);
        a_vm->RegisterFunction("ProxyRaceKey", kClass, ProxyRaceKey);
        a_vm->RegisterFunction("SceneIds", kClass, SceneIds);
        a_vm->RegisterFunction("SceneCount", kClass, SceneCount);
        a_vm->RegisterFunction("SceneAllTags", kClass, SceneAllTags);
        a_vm->RegisterFunction("SceneByName", kClass, SceneByName);
        a_vm->RegisterFunction("SceneExists", kClass, SceneExists);
        a_vm->RegisterFunction("ScenesReady", kClass, ScenesReady);
        a_vm->RegisterFunction("SceneName", kClass, SceneName);
        a_vm->RegisterFunction("SceneTags", kClass, SceneTags);
        a_vm->RegisterFunction("SceneHasTag", kClass, SceneHasTag);
        a_vm->RegisterFunction("SceneActorCount", kClass, SceneActorCount);
        a_vm->RegisterFunction("ScenePositionSex", kClass, ScenePositionSex);
        a_vm->RegisterFunction("ScenePositionRaceKey", kClass, ScenePositionRaceKey);
        a_vm->RegisterFunction("ScenePositionTags", kClass, ScenePositionTags);
        a_vm->RegisterFunction("SceneFurniture", kClass, SceneFurniture);
        a_vm->RegisterFunction("SceneEnabled", kClass, SceneEnabled);
        a_vm->RegisterFunction("SetSceneEnabled", kClass, SetSceneEnabled);
        a_vm->RegisterFunction("SceneTotal", kClass, SceneTotal);
        a_vm->RegisterFunction("ScenesForActors", kClass, ScenesForActors);
        a_vm->RegisterFunction("LowerCase", kClass, LowerCase);
        a_vm->RegisterFunction("ContainsText", kClass, ContainsText);
        a_vm->RegisterFunction("StartsWithText", kClass, StartsWithText);
        a_vm->RegisterFunction("SceneIdAt", kClass, SceneIdAt);
        a_vm->RegisterFunction("SceneIndexOf", kClass, SceneIndexOf);
        a_vm->RegisterFunction("RaceByEditorID", kClass, RaceByEditorID);
        a_vm->RegisterFunction("RaceEditorID", kClass, RaceEditorID);
        a_vm->RegisterFunction("AllRaceKeys", kClass, AllRaceKeys);
        a_vm->RegisterFunction("RacesForKey", kClass, RacesForKey);
        a_vm->RegisterFunction("AddRaceKey", kClass, AddRaceKey);
        a_vm->RegisterFunction("ProxyTags", kClass, ProxyTags);
        a_vm->RegisterFunction("ProxyHasTag", kClass, ProxyHasTag);
        a_vm->RegisterFunction("ThreadStage", kClass, ThreadStage);
        a_vm->RegisterFunction("ThreadStageCount", kClass, ThreadStageCount);
        a_vm->RegisterFunction("ThreadCum", kClass, ThreadCum);
        a_vm->RegisterFunction("ProxyStageCount", kClass, ProxyStageCount);
        a_vm->RegisterFunction("ProxyCum", kClass, ProxyCum);
        a_vm->RegisterFunction("OrgasmCount", kClass, OrgasmCount);
        a_vm->RegisterFunction("SetOrgasmCount", kClass, SetOrgasmCount);
        a_vm->RegisterFunction("AggressorOrgasms", kClass, AggressorOrgasms);
        a_vm->RegisterFunction("SetAggressorOrgasms", kClass, SetAggressorOrgasms);
        a_vm->RegisterFunction("Gender", kClass, Gender);
        a_vm->RegisterFunction("ActorArray", kClass, ActorArray);
        a_vm->RegisterFunction("Without", kClass, Without);
        a_vm->RegisterFunction("IsValidActor", kClass, IsValidActor);
        a_vm->RegisterFunction("ActorSex", kClass, ActorSex);
        a_vm->RegisterFunction("ValidateActor", kClass, ValidateActor);
        a_vm->RegisterFunction("SetForcedSex", kClass, SetForcedSex);
        a_vm->RegisterFunction("GetForcedSex", kClass, GetForcedSex);
        a_vm->RegisterFunction("SetStripFlag", kClass, SetStripFlag);
        a_vm->RegisterFunction("GetStripFlag", kClass, GetStripFlag);
        a_vm->RegisterFunction("ClearStripFlags", kClass, ClearStripFlags);
        a_vm->RegisterFunction("SetFormValue", kClass, SetFormValue);
        a_vm->RegisterFunction("GetFormValue", kClass, GetFormValue);
        a_vm->RegisterFunction("GetFormKeys", kClass, GetFormKeys);
        a_vm->RegisterFunction("ActorsWithValue", kClass, ActorsWithValue);
        a_vm->RegisterFunction("ClearFormValues", kClass, ClearFormValues);
        a_vm->RegisterFunction("FurnitureType", kClass, FurnitureType);
        a_vm->RegisterFunction("FurnitureIsA", kClass, FurnitureIsA);
        a_vm->RegisterFunction("FindFurniture", kClass, FindFurniture);
        a_vm->RegisterFunction("BuilderSetVictim", kClass, BuilderSetVictim);
        a_vm->RegisterFunction("RemoveHooks", kClass, RemoveHooks);
        a_vm->RegisterFunction("TrackForm", kClass, TrackForm);
        a_vm->RegisterFunction("TrackedCallbacks", kClass, TrackedCallbacks);
        a_vm->RegisterFunction("IsTracked", kClass, IsTracked);
        a_vm->RegisterFunction("RegisterHook", kClass, RegisterHook);
        a_vm->RegisterFunction("RegisteredHooks", kClass, RegisteredHooks);
        a_vm->RegisterFunction("ThreadSetVar", kClass, ThreadSetVar);
        a_vm->RegisterFunction("ThreadGetVar", kClass, ThreadGetVar);
        a_vm->RegisterFunction("ThreadInteractions", kClass, ThreadInteractions);
        a_vm->RegisterFunction("ActorsOfSize", kClass, ActorsOfSize);
        a_vm->RegisterFunction("PrintConsole", kClass, PrintConsole);
        a_vm->RegisterFunction("IsGodMode", kClass, IsGodMode);
        a_vm->RegisterFunction("InFreeCamera", kClass, InFreeCamera);
        a_vm->RegisterFunction("SetFreeCamera", kClass, SetFreeCamera);
        logger::info("Papyrus: natives bound");
        return true;
    }
}
