#include "modeling/RelationCommands.h"
#include "modeling/ConstraintSolver.h"
#include <algorithm>
#include <cmath>
#include <set>
#include <map>
#include <cctype>
#include <stdexcept>
namespace thecad::modeling {
namespace {
const SketchEntity& entity(const Sketch& s,const std::string& id){return referencedSketchEntity(s,id);}
SketchPointRef ref(const SketchEntity& e){return {e.id,isCircular(e.kind)?PointRole::Center:PointRole::First};}
double length(const SketchEntity& e){return e.kind==EntityKind::Circle?6.28318530717958647692*e.radius:std::hypot(e.second.x-e.first.x,e.second.y-e.first.y);}
void require(bool v,const char* text){if(!v)throw std::runtime_error(text);}
}
const char* relationName(RelationKind k){switch(k){
case RelationKind::Coincident:return "Coincident";case RelationKind::Horizontal:return "Horizontal";case RelationKind::Vertical:return "Vertical";
case RelationKind::FixedPoint:return "Fix Point";case RelationKind::Parallel:return "Parallel";case RelationKind::Perpendicular:return "Perpendicular";case RelationKind::Tangent:return "Tangent";
case RelationKind::PointOnLine:return "Point on Line";case RelationKind::PointOnCircle:return "Point on Circle";
case RelationKind::Midpoint:return "Midpoint";
case RelationKind::Collinear:return "Collinear";case RelationKind::Equal:return "Equal";case RelationKind::Concentric:return "Concentric";case RelationKind::EqualCurveLength:return "Equal Curve Length";case RelationKind::FixedEntity:return "Fix";
}return "Unsupported relation";}
std::vector<RelationKind> availableRelations(const Sketch& s,const std::vector<std::string>& ids){
    if(ids.empty() || std::set<std::string>(ids.begin(),ids.end()).size()!=ids.size())return {};
    std::vector<const SketchEntity*> selected;bool hasSketchEntity=false,allSketchEntities=true;for(const auto& id:ids){auto e=std::find_if(s.entities.begin(),s.entities.end(),[&](const auto& v){return v.id==id;});if(e==s.entities.end()){if(!sketchModelReference(s,id))return {};allSketchEntities=false;selected.push_back(&referencedSketchEntity(s,id));}else{hasSketchEntity=true;selected.push_back(&*e);}}
    // SolidWorks requires at least one sketch entity in a relation. Model
    // geometry can anchor it, but model geometry is never constrained to itself.
    if(!hasSketchEntity)return {};
    const auto all=[&](EntityKind kind){return std::all_of(selected.begin(),selected.end(),[&](const auto* e){return e->kind==kind;});};
    const bool lines=all(EntityKind::Line),circles=all(EntityKind::Circle),points=all(EntityKind::Point);
    const bool circular=std::all_of(selected.begin(),selected.end(),[](const auto* e){return isCircular(e->kind);});
    std::vector<RelationKind> result;
    if(lines || (points && ids.size()>=2)){result.push_back(RelationKind::Horizontal);result.push_back(RelationKind::Vertical);}
    if(lines && ids.size()>=2){result.push_back(RelationKind::Collinear);if(ids.size()==2)result.push_back(RelationKind::Perpendicular);result.push_back(RelationKind::Parallel);result.push_back(RelationKind::Equal);}
    if(points && ids.size()>=2)result.push_back(RelationKind::Coincident);
    if(circular && ids.size()>=2){
        result.push_back(RelationKind::Concentric);result.push_back(RelationKind::Equal);
        if(circles)result.push_back(RelationKind::EqualCurveLength);
    }
    if(ids.size()==2){
        const auto a=selected[0]->kind,b=selected[1]->kind;
        if((a==EntityKind::Line && isCircular(b))||(b==EntityKind::Line && isCircular(a))){
            result.push_back(RelationKind::Tangent);
            if(a==EntityKind::Circle || b==EntityKind::Circle)result.push_back(RelationKind::EqualCurveLength);
        }
        if(circular)result.push_back(RelationKind::Tangent);
        if((a==EntityKind::Point && b==EntityKind::Circle)||(b==EntityKind::Point && a==EntityKind::Circle)){result.push_back(RelationKind::Concentric);result.push_back(RelationKind::PointOnCircle);}
        if((a==EntityKind::Point && b==EntityKind::Line)||(b==EntityKind::Point && a==EntityKind::Line)){result.push_back(RelationKind::PointOnLine);result.push_back(RelationKind::Midpoint);}
    }
    if(allSketchEntities && (lines || circles || points || std::all_of(selected.begin(),selected.end(),[](const auto* e){return e->kind==EntityKind::Line || e->kind==EntityKind::Circle || e->kind==EntityKind::Point;})))result.push_back(RelationKind::FixedEntity);
    return result;
}
std::vector<RelationGroup> relationGroups(const Sketch& sketch){
    std::vector<RelationGroup> groups;std::map<std::string,std::size_t> indices;
    for(const auto& r:sketch.relations){
        const auto key=r.groupId.empty()?"relation:"+r.id:"group:"+r.groupId;
        auto [found,inserted]=indices.emplace(key,groups.size());
        if(inserted)groups.push_back({r.id,r.kind,{},{}});
        auto& group=groups[found->second];group.relationIds.push_back(r.id);
        for(const auto& ref:{r.first,r.second})if(!ref.entityId.empty() && std::find(group.entityIds.begin(),group.entityIds.end(),ref.entityId)==group.entityIds.end())group.entityIds.push_back(ref.entityId);
    }
    return groups;
}
void validateRelationGroups(const Sketch& sketch){
    std::map<std::string,const SketchRelation*> first;
    for(const auto& r:sketch.relations)if(!r.groupId.empty()){
        require(r.kind==RelationKind::Equal || r.kind==RelationKind::EqualCurveLength,"Only Equal relations can share an equality group.");
        require(r.groupId.size()<=128 && std::all_of(r.groupId.begin(),r.groupId.end(),[](unsigned char c){return std::isalnum(c) || c=='-' || c=='_';}),"Invalid equality group ID.");
        auto [found,inserted]=first.emplace(r.groupId,&r);
        if(!inserted)require(found->second->kind==r.kind && found->second->first.entityId==r.first.entityId,"An equality group must have one kind and shared reference entity.");
    }
}
Sketch addSelectionRelations(const Sketch& s,RelationKind kind,const std::vector<std::string>& ids,const std::string& prefix){
    const auto allowed=availableRelations(s,ids);require(std::find(allowed.begin(),allowed.end(),kind)!=allowed.end(),"This relation does not apply to the current selection.");
    auto candidate=s;int n=0;
    const auto add=[&](SketchPointRef a,SketchPointRef b,const SketchEntity* frozen=nullptr){SketchRelation r;r.id=prefix+"-"+std::to_string(++n);r.kind=kind;r.first=a;r.second=b;if(frozen){r.fixedPosition=frozen->first;r.fixedSecond=frozen->second;r.fixedRadius=frozen->radius;}candidate.relations.push_back(r);};
    if(kind==RelationKind::FixedEntity){for(const auto& id:ids){const auto& e=entity(s,id);add(ref(e),{},&e);}}
    else if((kind==RelationKind::Horizontal || kind==RelationKind::Vertical) && entity(s,ids.front()).kind==EntityKind::Line){for(const auto& id:ids)if(!sketchModelReference(s,id))add({id,PointRole::First},{id,PointRole::Second});}
    else if(kind==RelationKind::PointOnLine || kind==RelationKind::PointOnCircle || kind==RelationKind::Midpoint){const auto& a=entity(s,ids[0]);const auto& b=entity(s,ids[1]);add(ref(a.kind==EntityKind::Point?a:b),ref(a.kind==EntityKind::Point?b:a));}
    else for(std::size_t i=1;i<ids.size();++i)add(ref(entity(s,ids[0])),ref(entity(s,ids[i])));
    if(kind==RelationKind::Equal || kind==RelationKind::EqualCurveLength)for(std::size_t i=s.relations.size();i<candidate.relations.size();++i)candidate.relations[i].groupId=prefix;
    return requireSolvedSketch(solvePlanarSketch(candidate));
}
bool isNewRelation(RelationKind kind){return int(kind)>=int(RelationKind::Collinear);}
void validateNewRelation(const Sketch& s,const SketchRelation& r,bool geometry){
    const auto& a=entity(s,r.first.entityId);
    if(r.kind==RelationKind::Midpoint){
        const auto& b=entity(s,r.second.entityId);
        require(a.id!=b.id && b.kind==EntityKind::Line && r.second.role==PointRole::First && r.first.role!=PointRole::Origin && r.first.role!=PointRole::Midpoint,"Midpoint requires a point on a different line.");
        const auto p=sketchPointValue(s,r.first);if(geometry)require(std::hypot(p.x-(b.first.x+b.second.x)/2,p.y-(b.first.y+b.second.y)/2)<1e-6,"Midpoint relation is not satisfied.");return;
    }
    if(r.kind==RelationKind::FixedEntity){
        require(!sketchModelReference(s,a.id),"Model reference geometry is fixed by its source and cannot receive a Fix relation.");
        require(a.kind==EntityKind::Line || a.kind==EntityKind::Circle || a.kind==EntityKind::Point,"Fix supports lines, circles and points.");
        require(r.first.role==ref(a).role && r.second.role==PointRole::Origin && r.second.entityId.empty(),"Invalid fixed-entity references.");
        for(const double value:{r.fixedPosition.x,r.fixedPosition.y,r.fixedSecond.x,r.fixedSecond.y,r.fixedRadius})require(std::isfinite(value)&&std::abs(value)<=1e9,"Invalid fixed-entity snapshot.");
        if(a.kind==EntityKind::Circle)require(r.fixedRadius>1e-7,"Invalid fixed radius.");
        if(geometry){require(a.first.x==r.fixedPosition.x && a.first.y==r.fixedPosition.y,"Fixed entity moved.");if(a.kind==EntityKind::Line)require(a.second.x==r.fixedSecond.x && a.second.y==r.fixedSecond.y,"Fixed line endpoint moved.");if(a.kind==EntityKind::Circle)require(std::abs(a.radius-r.fixedRadius)<1e-6,"Fixed circle changed size.");}return;
    }
    const auto& b=entity(s,r.second.entityId);const auto allowed=availableRelations(s,{a.id,b.id});require(std::find(allowed.begin(),allowed.end(),r.kind)!=allowed.end(),"Invalid relation entity types.");
    require(r.first.role==ref(a).role && r.second.role==ref(b).role,"Invalid relation reference roles.");if(!geometry)return;
    if(r.kind==RelationKind::Equal){const double x=isCircular(a.kind)?a.radius:length(a),y=isCircular(b.kind)?b.radius:length(b);require(std::abs(x-y)<1e-6,"Equal relation is not satisfied.");}
    else if(r.kind==RelationKind::EqualCurveLength)require(std::abs(length(a)-length(b))<1e-6,"Equal curve lengths are not satisfied.");
    else if(r.kind==RelationKind::Concentric)require(sketchPointValue(s,r.first).x==sketchPointValue(s,r.second).x &&
                                                     sketchPointValue(s,r.first).y==sketchPointValue(s,r.second).y,"Concentric centers are not coincident.");
    else if(r.kind==RelationKind::Collinear){const double ux=a.second.x-a.first.x,uy=a.second.y-a.first.y,vx=b.second.x-b.first.x,vy=b.second.y-b.first.y,al=length(a),bl=length(b);require(al>1e-7&&bl>1e-7&&std::abs(ux*vy-uy*vx)<=1e-7*al*bl && std::abs(ux*(b.first.y-a.first.y)-uy*(b.first.x-a.first.x))/al<1e-6,"Collinear relation is not satisfied.");}
}
}
