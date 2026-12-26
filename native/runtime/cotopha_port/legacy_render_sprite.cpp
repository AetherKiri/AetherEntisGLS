#include "compatibility/sdk/legacy/gls.h"
#include "runtime/cotopha_port/legacy_render_sprite.h"
#include "runtime/cotopha_port/legacy_sprite.h"
#include "runtime/cotopha_port/legacy_sprite_draw.h"
#include "runtime/cotopha_port/legacy_window.h"
#include "runtime/cotopha_port/legacy_motion_graphics.h"
#include "runtime/cotopha_port/legacy_super_sprite.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <cwchar>
#include <memory>
#include <vector>

namespace {
using namespace SakuraGL;
using Vec = S3DDVector;
constexpr double radians = 3.14159265358979323846 / 180.0;
struct Lock {
    Lock() { SSystem::Lock(); }
    ~Lock() { SSystem::Unlock(); }
};

Vec ReadVector(ECSStructureInterface& v) {
    return Vec(v.GetMemberAsReal(L"x",0),v.GetMemberAsReal(L"y",0),v.GetMemberAsReal(L"z",0));
}
bool Finite(const Vec& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

struct Plane {
    int width=0, height=0;
    double cx=0, cy=0;
    std::vector<uint32_t> argb;
};

struct Joint {
    std::vector<std::shared_ptr<Plane>> models;
    std::array<SGLBezierCurves<Vec>,3> curves;
    Vec position{0,0,0}, rotation{0,0,0}, scale{1,1,1};
    uint64_t elapsed=0;
    uint32_t duration=0;
    int mode=0;
    unsigned revision=0;

    void Sample(double t) {
        Vec* values[]={&position,&rotation,&scale};
        for(size_t i=0;i<curves.size();++i)
            if(curves[i].GetLength()) *values[i]=curves[i].PointAt(t);
        ++revision;
    }
    void Advance(uint32_t ms) {
        if(!duration || !ms) return;
        elapsed+=ms;
        if(mode==1) elapsed%=duration;
        if(mode==2) elapsed%=2ull*duration;
        double t=double(elapsed)/duration;
        if(!mode && t>=1) { duration=0; t=1; }
        Sample(t>1 ? 2-t : t);
    }
};

// The script names the Windows backend. Bind its device lifetime to the
// existing SDK window and use its GL context for frame presentation.
class FrameDevice final : public ECSObject {
    ECSReference window_;
public:
    DECLARE_CLASS_INFO(FrameDevice, ECSObject)
    FrameDevice() { m_vtType = csvtObject; }
    ~FrameDevice() override { window_.SetReference(nullptr, nullptr); }
    const wchar_t* GetTypeName() const override { return L"D3DRenderDevice"; }
    ECSObject* GetTypeOf(const wchar_t* name) override {
        return name && !std::wcscmp(name, GetTypeName()) ? this : ECSObject::GetTypeOf(name);
    }
    ECSObject* Duplicate() override {
        auto* copy = new FrameDevice;
        copy->window_.SetReference(window_.m_pRef, nullptr);
        return copy;
    }
    ESLError Move(ECSContext& context, ECSObject* source) override {
        auto* other = ESLTypeCast<FrameDevice>(ECSObject::GetEntity(source));
        if (!other) return eslErrInvalidParam;
        window_.SetReference(other->window_.m_pRef, &context);
        context.delete_CSObject(source);
        return eslErrSuccess;
    }
    ESLError UnaryOperate(ECSContext&, CSUnaryOperatorType) override { return eslErrNotSupported; }
    ESLError Operate(ECSContext&, CSOperatorType, ECSObject*) override { return eslErrNotSupported; }
    ESLError Compare(ECSContext&, int&, CSCompareType, ECSObject&) override { return eslErrNotSupported; }
    ECSObject* GetVariableAt(int i) override { return i == -1 ? &window_ : ECSObject::GetVariableAt(i); }
    void IndexAllMember() override {
        ECSObject::IndexAllMember();
        window_.IndexAllMember();
        window_.m_pParent = this;
        window_.m_nIndex = -1;
    }
    void CleanupAllReference(ECSContext& c) override { window_.CleanupAllReference(c); }
    ESLError CommitAllReference(ECSContext& c) override { return window_.CommitAllReference(c); }
    ESLError GetFunction(ECSContext&, int& index, const wchar_t* name) override {
        if (!std::wcscmp(name, L"Initialize")) index = 0;
        else if (!std::wcscmp(name, L"Release")) index = 1;
        else return eslErrNotSupported;
        return eslErrSuccess;
    }
    ECSWindow* Window() const { return ESLTypeCast<ECSWindow>(window_.m_pRef); }
    ESLError CallFunction(ECSContext& c, int index, ECSObjArray<ECSObject>& args) override {
        if (index != 0 && index != 1) return eslErrInvalidParam;
        if (auto error = c.VerifyArgumentCount(args, index ? 1 : 2)) return error;
        ECSWindow* window = nullptr;
        if (!index) {
            window = ESLTypeCast<ECSWindow>(c.GetArgumentObjectAs(args, 1, L"Window"));
            if (!window) return eslErrInvalidParam;
            LegacyMotionGLParent parent;
            if (!CaptureLegacyMotionGLParent(*window, parent))
                return c.PushObject(c.new_CSInteger(eslErrNotSupported));
        }
        window_.SetReference(window, &c);
        return c.PushObject(c.new_CSInteger(0));
    }
};
IMPLEMENT_CLASS_INFO(FrameDevice, ECSObject)

class FrameSprite final : public ECSSuperSprite {
    static constexpr int initialize = 8192;
public:
    const wchar_t* GetTypeName() const override { return L"D3DFrameSprite"; }
    ECSObject* GetTypeOf(const wchar_t* name) override {
        return name && !std::wcscmp(name, GetTypeName()) ? this : ECSSuperSprite::GetTypeOf(name);
    }
    ECSObject* Duplicate() override {
        Lock lock;
        auto copy = std::make_unique<FrameSprite>();
        if (copy->CopySprite(*this)) return nullptr;
        return copy.release();
    }
    ESLError GetFunction(ECSContext& c, int& index, const wchar_t* name) override {
        if (std::wcscmp(name, L"Initialize")) return ECSSuperSprite::GetFunction(c, index, name);
        index = initialize;
        return eslErrSuccess;
    }
    ESLError CallFunction(ECSContext& c, int index, ECSObjArray<ECSObject>& args) override {
        if (index != initialize) return ECSSuperSprite::CallFunction(c, index, args);
        if (auto error = c.VerifyArgumentCount(args, 2)) return error;
        auto* device = ESLTypeCast<FrameDevice>(c.GetArgumentObjectAs(args, 1, L"D3DRenderDevice"));
        Lock lock;
        auto* window = device ? device->Window() : nullptr;
        if (!window || !window->NativeWindow()) return c.PushObject(c.new_CSInteger(eslErrInvalidParam));
        SGLSize size;
        if (window->NativeWindow()->GetDisplaySize(size) || size.w <= 0 || size.h <= 0 ||
            uint64_t(size.w) * size.h > 0x4000000) return c.PushObject(c.new_CSInteger(eslErrGeneral));
        const auto status = sprite_->CreateBuffer(size.w, size.h, formatImageARGB, 32);
        if (!status) RecordLegacyImageCreation(formatImageARGB, size.w, size.h);
        return c.PushObject(c.new_CSInteger(status));
    }
};

class ModelObject final : public ECSObject {
public:
    DECLARE_CLASS_INFO(ModelObject,ECSObject)
    std::shared_ptr<Plane> plane;
    std::shared_ptr<Joint> joint;
    explicit ModelObject(bool isJoint) {
        m_vtType=csvtObject;
        if(isJoint) joint=std::make_shared<Joint>();
        else plane=std::make_shared<Plane>();
    }
    const wchar_t* GetTypeName() const override { return joint ? L"ModelJoint" : L"PolygonModel"; }
    ECSObject* Duplicate() override {
        Lock lock;
        auto* copy=new ModelObject(bool(joint));
        if(joint) *copy->joint=*joint;
        return copy;
    }
    ESLError Move(ECSContext& context,ECSObject* source) override {
        auto* other=ESLTypeCast<ModelObject>(ECSObject::GetEntity(source));
        if(!joint || !other || !other->joint) return eslErrInvalidParam;
        Lock lock;
        const auto revision=joint->revision;
        if(other!=this) *joint=*other->joint;
        joint->revision=revision+1;
        context.delete_CSObject(source);
        return eslErrSuccess;
    }
    ESLError UnaryOperate(ECSContext&,CSUnaryOperatorType) override { return eslErrInvalidParam; }
    ESLError Operate(ECSContext&,CSOperatorType,ECSObject*) override { return eslErrInvalidParam; }
    ESLError Compare(ECSContext&,int&,CSCompareType,ECSObject&) override { return eslErrInvalidParam; }
    ESLError GetFunction(ECSContext&,int& index,const wchar_t* name) override {
        static const wchar_t* methods[]={L"CreateImagePolygon",L"AddModelRef",L"SetBezierCurve",
            L"BeginActivation",L"FlushActivation",L"IsActivation",L"ClearModelRef"};
        for(index=joint?1:0;index<(joint?7:1);++index)
            if(!std::wcscmp(methods[index],name)) return eslErrSuccess;
        index=-1;
        return ESLErrorMsg("Unknown GLS3 image model method");
    }
    ESLError CallFunction(ECSContext& context,int index,ECSObjArray<ECSObject>& args) override {
        Lock lock;
        auto result=[&](int value=0){return context.PushObject(new ECSInteger(value));};
        ESLError error;
        if(plane) {
            if(index!=0) return eslErrInvalidParam;
            if((error=CreatePlane(context,args))) return error;
            return result();
        }
        if(index==1) {
            if((error=context.VerifyArgumentCount(args,2))) return error;
            auto* model=ESLTypeCast<ModelObject>(context.GetArgumentObjectAs(args,1,L"PolygonModel"));
            if(!model || !model->plane) return eslErrInvalidParam;
            joint->models.push_back(model->plane);
            ++joint->revision;
        } else if(index==2) {
            if((error=context.VerifyArgumentCount(args,1,4))) return error;
            std::array<SGLBezierCurves<Vec>,3> curves;
            for(int i=0;i<3;++i) {
                auto* array=ESLTypeCast<ECSArray>(context.GetArgumentObjectAs(args,i+1,L"Array"));
                const size_t count=array?array->m_varArray.GetSize():0;
                if(!count) continue;
                if((count-1)%3) return eslErrInvalidParam;
                auto& curve=curves[i];
                curve.SetLength(count==1?4:count);
                for(size_t n=0;n<curve.GetLength();++n) {
                    auto* v=ESLTypeCast<ECSStructureInterface>(ECSObject::GetEntity(array->m_varArray.GetAt(count==1?0:n)));
                    if(!v) return eslErrInvalidParam;
                    const auto value=ReadVector(*v);
                    if(!Finite(value)) return eslErrInvalidParam;
                    curve.SetAt(n,value);
                }
            }
            joint->curves=curves;
        } else if(index==3) {
            int duration,mode;
            if((error=context.VerifyArgumentCount(args,2,3)) ||
               (error=context.GetArgumentAsInt(duration,args,1,0)) ||
               (error=context.GetArgumentAsInt(mode,args,2,0))) return error;
            if(duration<0 || mode<0 || mode>2) return eslErrInvalidParam;
            if(joint->curves[1].GetLength() || joint->curves[2].GetLength()) {
                joint->rotation=Vec(0,0,0);
                joint->scale=Vec(1,1,1);
            }
            joint->elapsed=0;
            joint->duration=duration;
            joint->mode=mode;
            joint->Sample(duration?0:1);
        } else {
            if((error=context.VerifyArgumentCount(args,1))) return error;
            if(index==4) { joint->duration=0; joint->Sample(1); }
            else if(index==5) return result(joint->duration ? -1 : 0);
            else if(index==6) { joint->models.clear(); ++joint->revision; }
            else return eslErrInvalidParam;
        }
        return result();
    }
private:
    ESLError CreatePlane(ECSContext& context,ECSObjArray<ECSObject>& args) {
        ESLError error;
        int frame;
        if((error=context.VerifyArgumentCount(args,2,8)) ||
           (error=context.GetArgumentAsInt(frame,args,2,0))) return error;
        auto* source=ESLTypeCast<ECSResource>(context.GetArgumentObjectAs(args,1,L"Resource"));
        auto* image=source?source->GetImage():nullptr;
        if(!image || frame<0 || size_t(frame)>=image->GetFrameCount()) return eslErrInvalidParam;
        std::unique_ptr<SGLImageObject> texture(image->NewReference(nullptr,frame));
        if(!texture) return eslErrGeneral;
        const auto size=texture->GetImageSize();
        SGLRect rect(0,0,size.w-1,size.h-1);
        if(auto* r=ESLTypeCast<ECSStructureInterface>(context.GetArgumentObjectAs(args,3,L"Rect"))) {
            rect=SGLRect(r->GetMemberAsInt(L"left",0),r->GetMemberAsInt(L"top",0),
                         r->GetMemberAsInt(L"right",rect.right),r->GetMemberAsInt(L"bottom",rect.bottom));
        }
        if(rect.left<0 || rect.top<0 || rect.right>=size.w || rect.bottom>=size.h ||
           rect.IsEmpty() || uint64_t(rect.GetWidth())*rect.GetHeight()>0x4000000) return eslErrInvalidParam;
        Plane next;
        next.width=rect.GetWidth(); next.height=rect.GetHeight();
        next.cx=(next.width-1)*0.5; next.cy=(next.height-1)*0.5;
        if(auto* center=ESLTypeCast<ECSStructureInterface>(context.GetArgumentObjectAs(args,4,L"Vector2D"))) {
            next.cx=center->GetMemberAsReal(L"x",next.cx+rect.left)-rect.left;
            next.cy=center->GetMemberAsReal(L"y",next.cy+rect.top)-rect.top;
        }
        // Only unlit finite image polygons are handled by this renderer.
        if(args.GetSize()>5 && ECSObject::GetEntity(args.GetAt(5)))
            return ESLErrorMsg("Custom model surface attributes are unsupported");
        next.argb.resize(size_t(next.width)*next.height);
        for(int y=0;y<next.height;++y) for(int x=0;x<next.width;++x) {
            SGLPalette pixel;
            if(texture->GetPixelRGBA(pixel,x+rect.left,y+rect.top)) return eslErrGeneral;
            next.argb[size_t(y)*next.width+x]=pixel.ui32;
        }
        *plane=std::move(next);
        return eslErrSuccess;
    }
};
IMPLEMENT_CLASS_INFO(ModelObject,ECSObject)

// Project the plane into a transparent sprite. Its parent handles the same
// clipping, priorities and transitions as any other GLS3 child.
class RenderLayer final : public SGLSprite {
public:
    std::shared_ptr<Joint> root;
    Vec eye{0,0,0},target{0,0,1};
    S3DVector screen{0,0,0};
    SGLRect clip;
    double roll=0;
    SGLImage frame;
    unsigned revision=0;
    bool dirty=true;

    ~RenderLayer() override { AttachImage(nullptr); }
    void AdvanceTime(uint32_t ms) override {
        if(root && LegacyEffectAnimationEnabled()) root->Advance(ms);
        if(root && revision!=root->revision) NotifyUpdate();
        SGLSprite::AdvanceTime(ms);
    }
    void PrepareDrawFrame() override {
        if(dirty || (root && revision!=root->revision)) Render();
        SGLSprite::PrepareDrawFrame();
    }
    void Render() {
        if(!GetAttachedImage()) return;
        SGLImageInfo info{};
        auto* pixels=frame.LockBuffer(info,SGLImageObject::lockWrite);
        if(!pixels) return;
        for(unsigned y=0;y<info.height;++y)
            std::memset(pixels+ptrdiff_t(y)*info.pitchLine,0,size_t(info.width)*4);
        if(root) {
            const Vec angles=root->rotation*radians;
            S3DDMatrix model(1,1,1),view(1,1,1);
            model.RevolveOnZ(std::sin(angles.z),std::cos(angles.z));
            model.RevolveOnY(std::sin(angles.y),std::cos(angles.y));
            model.RevolveOnX(std::sin(angles.x),std::cos(angles.x));
            view.RevolveOnZ(std::sin(roll),std::cos(roll));
            view.RevolveByAngleOn(target-eye);
            Vec u(root->scale.x,0,0),v(0,root->scale.y,0),origin=root->position-eye;
            model.RevolveVector(u); model.RevolveVector(v);
            view.RevolveVector(u); view.RevolveVector(v); view.RevolveVector(origin);
            // Invert the three columns [u v origin] using cross products.
            // Dividing the first two ray coordinates by the third gives
            // perspective-correct texture coordinates, even across the near plane.
            const Vec normal=u*v, horizontal=v*origin, vertical=origin*u;
            const double det=normal|origin;
            for(const auto& plane:root->models) {
                if(plane->argb.empty()) continue;
                for(int y=clip.top;y<=clip.bottom;++y) {
                    auto* row=reinterpret_cast<uint32_t*>(pixels+ptrdiff_t(y)*info.pitchLine);
                    for(int x=clip.left;x<=clip.right;++x) {
                        const Vec ray(x-screen.x,y-screen.y,screen.z);
                        const double d=normal|ray;
                        if(d==0 || !(det*screen.z/d>=1)) continue;
                        const double sx=(horizontal|ray)/d+plane->cx+0.5;
                        const double sy=(vertical|ray)/d+plane->cy+0.5;
                        if(!(sx>=0 && sy>=0 && sx<plane->width && sy<plane->height)) continue;
                        const uint32_t color=plane->argb[size_t(sy)*plane->width+size_t(sx)];
                        const unsigned alpha=color>>24;
                        if(!alpha) continue;
                        if(alpha==255 || row[x]==0) { row[x]=color; continue; }
                        // The SDK's ARGB working format is premultiplied.
                        uint32_t combined=0;
                        for(unsigned shift=0;shift<32;shift+=8) {
                            const unsigned behind=((row[x]>>shift)&255)*(255-alpha);
                            const unsigned channel=((color>>shift)&255)+(behind+127)/255;
                            combined|=std::min(255u,channel)<<shift;
                        }
                        row[x]=combined;
                    }
                }
            }
            revision=root->revision;
        }
        frame.UnlockBuffer(SGLImageObject::lockWrite);
        dirty=false;
        NotifyUpdate();
    }
};

class RenderObject final : public ECSSprite {
public:
    RenderObject():ECSSprite(new RenderLayer) {}
    const wchar_t* GetTypeName() const override { return L"RenderSprite"; }
    ECSObject* GetTypeOf(const wchar_t* name) override { return ECSObject::GetTypeOf(name); }
    ECSObject* Duplicate() override { return new RenderObject; }
    ESLError Move(ECSContext&, ECSObject*) override { return eslErrInvalidParam; }
    ESLError GetFunction(ECSContext&,int& index,const wchar_t* name) override {
        static const wchar_t* methods[]={L"Initialize",L"Release",L"SetViewPoint",L"AttachRootJoint",L"UpdateRendering"};
        for(index=0;index<5;++index) if(!std::wcscmp(name,methods[index])) return eslErrSuccess;
        index=-1;
        return ESLErrorMsg("Unknown RenderSprite method");
    }
    ESLError CallFunction(ECSContext& context,int index,ECSObjArray<ECSObject>& args) override {
        Lock lock;
        auto& layer=static_cast<RenderLayer&>(*sprite_);
        auto result=[&](int value=0){return context.PushObject(new ECSInteger(value));};
        ESLError error;
        if(index==0) {
            int priority;
            if((error=context.VerifyArgumentCount(args,3,7)) ||
               (error=context.GetArgumentAsInt(priority,args,2,0))) return error;
            auto* owner=ESLTypeCast<ECSSprite>(context.GetArgumentObjectAs(args,1,L"Sprite"));
            if(!owner || owner==this) return result(eslErrInvalidParam);
            auto& parent=owner->NativeSprite();
            auto size=parent.GetImageSize();
            // The host window presents directly and has no backing sprite image.
            if(auto* window=ESLTypeCast<ECSWindow>(owner))
                if(window->NativeWindow()->GetDisplaySize(size)) return result(eslErrGeneral);
            if(size.w<=0 || size.h<=0 || uint64_t(size.w)*size.h>0x4000000) return result(eslErrInvalidParam);
            SGLRect clip(0,0,size.w-1,size.h-1);
            if(auto* rect=ESLTypeCast<ECSStructureInterface>(context.GetArgumentObjectAs(args,6,L"Rect")))
                clip&=SGLRect(rect->GetMemberAsInt(L"left",0),rect->GetMemberAsInt(L"top",0),
                              rect->GetMemberAsInt(L"right",size.w-1),rect->GetMemberAsInt(L"bottom",size.h-1));
            if(clip.IsEmpty()) return result(eslErrInvalidParam);
            if(layer.frame.CreateImage(size.w,size.h,formatImageARGB,32,SGLImageObject::bufferOnMemory))
                return result(eslErrGeneral);
            layer.clip=clip;
            double scale,aspect;
            if(!parent.GetProjectionScreen(layer.screen,scale,aspect))
                layer.screen=S3DVector(size.w*0.5,size.h*0.5,std::max(size.w,size.h));
            if(auto* old=layer.GetParent()) old->DetachChild(&layer);
            layer.AttachImage(&layer.frame);
            layer.ChangePriority(priority);
            parent.AddChild(&layer);
            layer.SetVisible(true);
        } else if(index==1) {
            if((error=context.VerifyArgumentCount(args,1))) return error;
            if(auto* parent=layer.GetParent()) parent->DetachChild(&layer);
            layer.AttachImage(nullptr);
            layer.root.reset();
            layer.frame.ReleaseBuffer();
            return result();
        } else if(index==2) {
            if((error=context.VerifyArgumentCount(args,4))) return error;
            auto* eye=ESLTypeCast<ECSStructureInterface>(context.GetArgumentObjectAs(args,1,L"Vector"));
            auto* target=ESLTypeCast<ECSStructureInterface>(context.GetArgumentObjectAs(args,2,L"Vector"));
            double roll;
            if(!eye || !target) return eslErrInvalidParam;
            if((error=context.GetArgumentAsReal(roll,args,3,0))) return error;
            if(!Finite(ReadVector(*eye)) || !Finite(ReadVector(*target)) || !std::isfinite(roll)) return eslErrInvalidParam;
            layer.eye=ReadVector(*eye); layer.target=ReadVector(*target); layer.roll=roll*radians;
        } else if(index==3) {
            if((error=context.VerifyArgumentCount(args,1,2))) return error;
            auto* joint=ESLTypeCast<ModelObject>(context.GetArgumentObjectAs(args,1,L"ModelJoint"));
            layer.root=joint?joint->joint:nullptr;
        } else if(index==4) {
            if((error=context.VerifyArgumentCount(args,1))) return error;
            layer.Render();
            return result();
        } else return eslErrInvalidParam;
        layer.dirty=true;
        layer.NotifyUpdate();
        return result();
    }
};
}

ECSObject* CreateLegacyRenderObject(const wchar_t* name) {
    if(!name) return nullptr;
    if (!std::wcscmp(name, L"D3DRenderDevice")) return new FrameDevice;
    if (!std::wcscmp(name, L"D3DFrameSprite")) return new FrameSprite;
    if(!std::wcscmp(name,L"PolygonModel")) return new ModelObject(false);
    if(!std::wcscmp(name,L"ModelJoint")) return new ModelObject(true);
    if(!std::wcscmp(name,L"RenderSprite")) return new RenderObject;
    return nullptr;
}
