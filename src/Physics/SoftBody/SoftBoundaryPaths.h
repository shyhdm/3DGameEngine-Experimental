#pragma once
#include <glm/glm.hpp>
#include <array>
#include <vector>
#include <map>
#include <algorithm>
#include <numeric>
#include <queue>
#include <limits>
#include <cmath>

namespace engine::soft_contact {
// Chen, Diaz, Yuksel (SIGGRAPH 2023), sections 3.2--3.5:
// closest boundary candidates must admit a connected tetrahedral traversal.
// This implementation uses double-precision barycentric clipping instead of
// the paper's optimized 2D ray frame. Branches at shared edges are retained.
class BoundaryPaths final {
public:
    using Point=glm::dvec3;using Indices=std::array<unsigned,4>;
    struct Bounds {Point low{std::numeric_limits<double>::max()},high{-std::numeric_limits<double>::max()};
        void add(Point p){low=glm::min(low,p);high=glm::max(high,p);}
        bool contains(Point p)const{return glm::all(glm::greaterThanEqual(p,low-Point(1e-9)))&&glm::all(glm::lessThanEqual(p,high+Point(1e-9)));}
        double distance2(Point p)const{auto d=glm::max(glm::max(low-p,p-high),Point(0));return glm::dot(d,d);}
    };
    struct Tet {Indices ids;std::array<int,4> neighbors{-1,-1,-1,-1};Point origin;glm::dmat3 inverse{0};Bounds bounds;bool valid=false,inverted=false;};
    struct Face {std::array<unsigned,3> ids;unsigned tet,opposite;Bounds bounds;Point normal{0};};
    struct Hit {unsigned tet,face;Point point,normal;glm::dvec4 weights;double depth;};
    std::vector<Point> points;std::vector<Tet> tets;std::vector<Face> faces;
    BoundaryPaths(std::vector<Point> positions,const std::vector<Indices>& indices,const std::vector<Point>& rest):points(std::move(positions)){
        struct Ref {unsigned tet,opposite;};std::map<std::array<unsigned,3>,Ref> open;
        for(auto ids:indices){Tet t;t.ids=ids;t.origin=points[ids[0]];glm::dmat3 edges(points[ids[1]]-t.origin,points[ids[2]]-t.origin,points[ids[3]]-t.origin);
            const double determinant=glm::determinant(edges);const double reference=glm::determinant(glm::dmat3(rest[ids[1]]-rest[ids[0]],rest[ids[2]]-rest[ids[0]],rest[ids[3]]-rest[ids[0]]));
            t.valid=std::isfinite(determinant)&&std::abs(determinant)>1e-18;t.inverted=determinant*reference<=0;if(t.valid)t.inverse=glm::inverse(edges);for(auto i:ids)t.bounds.add(points[i]);tets.push_back(t);
        }
        for(unsigned t=0;t<tets.size();++t)for(unsigned o=0;o<4;++o){std::array<unsigned,3> key;unsigned k=0;for(unsigned j=0;j<4;++j)if(j!=o)key[k++]=tets[t].ids[j];std::sort(key.begin(),key.end());auto [it,inserted]=open.emplace(key,Ref{t,o});
            if(!inserted){const auto ref=it->second;tets[t].neighbors[o]=int(ref.tet);tets[ref.tet].neighbors[ref.opposite]=int(t);open.erase(it);}
        }
        for(auto [key,ref]:open){auto ids=key;const auto opposite=tets[ref.tet].ids[ref.opposite];if(glm::dot(glm::cross(rest[ids[1]]-rest[ids[0]],rest[ids[2]]-rest[ids[0]]),rest[opposite]-rest[ids[0]])>0)std::swap(ids[1],ids[2]);
            Face f{ids,ref.tet,ref.opposite,{},{0,0,0}};for(auto i:ids)f.bounds.add(points[i]);const auto n=glm::cross(points[ids[1]]-points[ids[0]],points[ids[2]]-points[ids[0]]);const double len=glm::length(n);if(len>1e-15)f.normal=n/len;faces.push_back(f);
        }
        tetTree_.build(tets);faceTree_.build(faces);
    }
    glm::dvec4 bary(unsigned t,Point p)const{auto u=tets[t].inverse*(p-tets[t].origin);return {1-u.x-u.y-u.z,u.x,u.y,u.z};}
    std::vector<unsigned> containing(Point p)const{
        std::vector<unsigned> result;if(tetTree_.nodes.empty())return result;std::vector<unsigned> stack{0};
        while(!stack.empty()){const auto& n=tetTree_.nodes[stack.back()];stack.pop_back();if(!n.bounds.contains(p))continue;
            if(n.count){for(unsigned i=n.begin;i<n.begin+n.count;++i){auto t=tetTree_.items[i];if(!tets[t].valid||!tets[t].bounds.contains(p))continue;auto w=bary(t,p);if(glm::all(glm::greaterThanEqual(w,glm::dvec4(-1e-9)))&&glm::all(glm::lessThanEqual(w,glm::dvec4(1.000000001))))result.push_back(t);}}
            else{stack.push_back(n.left);stack.push_back(n.right);}
        }return result;
    }
    bool shortest(Point p,unsigned seed,Hit& hit,Point preferred=Point(0))const{
        if(seed>=tets.size()||!tets[seed].valid||faceTree_.nodes.empty())return false;
        using QueueItem=std::pair<double,unsigned>;std::priority_queue<QueueItem,std::vector<QueueItem>,std::greater<QueueItem>> queue;queue.push({faceTree_.nodes[0].bounds.distance2(p),0});double best=std::numeric_limits<double>::max();bool found=false;
        while(!queue.empty()){auto [distance,node]=queue.top();queue.pop();if(distance>best)break;const auto& n=faceTree_.nodes[node];
            if(!n.count){for(auto child:{n.left,n.right}){const double d=faceTree_.nodes[child].bounds.distance2(p);if(d<=best)queue.push({d,child});}continue;}
            for(unsigned i=n.begin;i<n.begin+n.count;++i){const auto fi=faceTree_.items[i];const auto& f=faces[fi];if(glm::dot(preferred,preferred)>.5&&glm::dot(f.normal,preferred)<.25)continue;if(tets[f.tet].inverted||!tets[f.tet].valid||glm::dot(f.normal,f.normal)<.5)continue;
                const auto q=closestTriangle(p,points[f.ids[0]],points[f.ids[1]],points[f.ids[2]]);const double d=glm::dot(p-q,p-q);if(d>=best||d<1e-18)continue;
                if(!validTraversal(q,p,f.tet,f.opposite,seed))continue;
                const double depth=-glm::dot(p-q,f.normal);if(depth<=1e-9)continue;
                hit={f.tet,fi,q,f.normal,bary(f.tet,q),depth};best=d;found=true;
            }
        }return found;
    }
    // Exposed for deterministic geometry checks (disconnected overlapping layers).
    bool validTraversal(Point surface,Point interior,unsigned start,unsigned entry,unsigned seed)const{
        struct Visit{unsigned tet,entry;double parameter;};std::vector<Visit> stack{{start,entry,0}};std::vector<bool> visited(tets.size(),false);const auto direction=interior-surface;
        while(!stack.empty()){auto v=stack.back();stack.pop_back();if(visited[v.tet])continue;visited[v.tet]=true;const auto& tet=tets[v.tet];if(!tet.valid)continue;
            const auto a=bary(v.tet,surface),b=bary(v.tet,surface+direction)-a;double low=-1e100,high=1e100;bool valid=true;
            for(unsigned j=0;j<4;++j){if(std::abs(b[j])<1e-14){if(a[j]<-1e-8){valid=false;break;}}else{const auto t=-a[j]/b[j];if(b[j]>0)low=std::max(low,t);else high=std::min(high,t);}}
            if(!valid||low>high+1e-8)continue;
            const bool parallel=std::abs(b[v.entry])<1e-14;const bool forward=b[v.entry]>=0;const double exit=forward?high:low;
            if(v.tet==seed&&((parallel&&1>=low-1e-8&&1<=high+1e-8)||(!parallel&&1>=std::min(v.parameter,exit)-1e-8&&1<=std::max(v.parameter,exit)+1e-8)))return true;
            // A ray exactly on a shared face may traverse either adjacent tet
            // without crossing its plane. Keep both topological branches.
            for(unsigned j=0;j<4;++j)if(j!=v.entry&&tet.neighbors[j]>=0){
                const bool coplanar=std::abs(a[j])<1e-8&&std::abs(b[j])<1e-14;
                const bool crossing=std::abs(a[j]+b[j]*exit)<1e-7;
                if(!coplanar&&!crossing)continue;const auto next=unsigned(tet.neighbors[j]);unsigned incoming=0;while(incoming<4&&tets[next].neighbors[incoming]!=int(v.tet))++incoming;
                if(incoming<4&&!visited[next])stack.push_back({next,incoming,coplanar?std::clamp(v.parameter,low,high):exit});
            }
        }return false;
    }
    static Point closestTriangle(Point p,Point a,Point b,Point c){
        auto ab=b-a,ac=c-a,ap=p-a;double d1=glm::dot(ab,ap),d2=glm::dot(ac,ap);if(d1<=0&&d2<=0)return a;
        auto bp=p-b;double d3=glm::dot(ab,bp),d4=glm::dot(ac,bp);if(d3>=0&&d4<=d3)return b;double vc=d1*d4-d3*d2;if(vc<=0&&d1>=0&&d3<=0)return a+ab*(d1/(d1-d3));
        auto cp=p-c;double d5=glm::dot(ab,cp),d6=glm::dot(ac,cp);if(d6>=0&&d5<=d6)return c;double vb=d5*d2-d1*d6;if(vb<=0&&d2>=0&&d6<=0)return a+ac*(d2/(d2-d6));double va=d3*d6-d5*d4;if(va<=0&&(d4-d3)>=0&&(d5-d6)>=0)return b+(c-b)*((d4-d3)/((d4-d3)+(d5-d6)));
        double inv=1/(va+vb+vc);return a+ab*(vb*inv)+ac*(vc*inv);
    }
private:
    struct Tree {
        struct Node {Bounds bounds;unsigned begin=0,count=0,left=0,right=0;};std::vector<Node> nodes;std::vector<unsigned> items;
        template<class Elements>void build(const Elements& elements){items.resize(elements.size());std::iota(items.begin(),items.end(),0u);if(!items.empty())split(elements,0,unsigned(items.size()));}
        template<class Elements>unsigned split(const Elements& e,unsigned begin,unsigned end){unsigned index=unsigned(nodes.size());nodes.emplace_back();Bounds bounds;for(unsigned i=begin;i<end;++i){bounds.add(e[items[i]].bounds.low);bounds.add(e[items[i]].bounds.high);}nodes[index].bounds=bounds;
            if(end-begin<=8){nodes[index].begin=begin;nodes[index].count=end-begin;return index;}auto span=bounds.high-bounds.low;int axis=span.y>span.x?1:0;if(span.z>span[axis])axis=2;const unsigned mid=(begin+end)/2;
            std::nth_element(items.begin()+begin,items.begin()+mid,items.begin()+end,[&](unsigned a,unsigned b){return e[a].bounds.low[axis]+e[a].bounds.high[axis]<e[b].bounds.low[axis]+e[b].bounds.high[axis];});const auto left=split(e,begin,mid),right=split(e,mid,end);nodes[index].left=left;nodes[index].right=right;return index;
        }
    } tetTree_,faceTree_;
};
}
