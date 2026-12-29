#include "XJScriptObjectService.h"
#include "ECS/XJEntityFactory.h"
#include "ECS/Component/XJTransformComponent.h"
#include "ECS/Component/XJColliderComponent.h"
#include "ECS/Component/XJRigidBodyComponent.h"
#include "ECS/Component/XJSceneAssetComponents.h"
#include "ECS/Component/Material/XJSurfaceMaterialComponent.h"
#include <limits>

namespace XJ {
namespace {
class Objects final : public IXJScriptObjectService {
public:
    Objects(XJScene& s, std::shared_ptr<XJEcsScriptEntityService> e, std::shared_ptr<IXJScriptPhysicsService> p)
        : scene(s), entities(std::move(e)), physics(std::move(p)) {}

    XJScriptEntityRef Spawn(std::string_view name, XJScriptVec3 p) override {
        if (name.empty() || !p.IsFinite()) return {};
        auto* e = XJEntityFactory::CreateWithTransform(scene, std::string(name));
        if (!e) return {};
        if (e->GetComponent<XJTransformComponent>().SetLocalPosition({p.X,p.Y,p.Z}) != XJTransformStatus::Success) {
            scene.DestroyEntity(e);
            return {};
        }
        return entities->Capture(*e);
    }

    bool AddComponent(XJScriptEntityRef ref, std::string_view name) override {
        auto e = live(ref);
        if (!e) return false;
        if (name == "MeshRenderer") ensure<XJSurfaceMaterialComponent>(*e);
        else if (name == "RigidBody") { ensure<XJRigidBodyComponent>(*e); dirty(*e); }
        else if (name == "Collider") { ensure<XJColliderComponent>(*e); dirty(*e); }
        else return false;
        return true;
    }

    bool CopyRenderer(XJScriptEntityRef target, XJScriptEntityRef source) override {
        auto t = live(target), s = live(source);
        if (!t || !s || !t->HasComponent<XJSurfaceMaterialComponent>() || !s->HasComponent<XJSurfaceMaterialComponent>()) return false;
        const auto& slots = s->GetComponent<XJSurfaceMaterialComponent>().XJGetSlots();
        if (slots.empty()) return false;
        if (t == s) return true;
        auto& renderer = t->GetComponent<XJSurfaceMaterialComponent>();
        renderer.ClearMeshes();
        for (const auto& slot : slots) renderer.AddMesh(slot.Mesh, slot.Material, slot.SubmeshIndex);
        if (s->HasComponent<XJMeshAssetRefComponent>()) ensure<XJMeshAssetRefComponent>(*t).Mesh = s->GetComponent<XJMeshAssetRefComponent>().Mesh;
        if (s->HasComponent<XJMaterialAssetRefComponent>()) ensure<XJMaterialAssetRefComponent>(*t).Materials = s->GetComponent<XJMaterialAssetRefComponent>().Materials;
        return true;
    }

    bool SetBox(XJScriptEntityRef ref, XJScriptVec3 size) override {
        auto e = live(ref);
        if (!e || !e->HasComponent<XJColliderComponent>() || !positive(size.X) || !positive(size.Y) || !positive(size.Z)) return false;
        XJColliderShape box;
        box.ShapeId = 1;
        box.Size = {float(size.X), float(size.Y), float(size.Z)};
        e->GetComponent<XJColliderComponent>().Shapes = {box};
        dirty(*e);
        return true;
    }
    bool SetMass(XJScriptEntityRef ref, double mass) override {
        auto e = live(ref);
        if (!e || !e->HasComponent<XJRigidBodyComponent>() || !positive(mass)) return false;
        e->GetComponent<XJRigidBodyComponent>().Mass = float(mass);
        dirty(*e);
        return true;
    }
private:
    static bool positive(double n) { return n > 0 && n <= std::numeric_limits<float>::max() && float(n) > 0; }
    template<class C> static C& ensure(XJEntity& e) { return e.HasComponent<C>() ? e.GetComponent<C>() : e.AddComponent<C>(); }
    std::shared_ptr<XJEntity> live(XJScriptEntityRef r) const {
        auto e = entities->Resolve(r);
        return e && !scene.IsPendingDestroy(e->GetEcsEntity()) ? e : nullptr;
    }
    void dirty(XJEntity& e) { if (physics) physics->MarkBodyDirty(e.XJGetUUID()); }
    XJScene& scene;
    std::shared_ptr<XJEcsScriptEntityService> entities;
    std::shared_ptr<IXJScriptPhysicsService> physics;
};
}
std::shared_ptr<IXJScriptObjectService> MakeScriptObjectService(XJScene& s,
    std::shared_ptr<XJEcsScriptEntityService> e, std::shared_ptr<IXJScriptPhysicsService> p) {
    return std::make_shared<Objects>(s,std::move(e),std::move(p));
}
}
