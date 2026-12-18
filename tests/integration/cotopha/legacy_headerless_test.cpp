// Asset-free execution images exercising the older, headerless Cotopha ABI.
#include "compatibility/sdk/legacy/gls.h"
#include "platform/sdl/system.h"
#include "runtime/cotopha_port/legacy_skin_manager.h"
#include "runtime/cotopha_port/legacy_sprite.h"
#include "runtime/cotopha_port/legacy_thread.h"
#include <sakuraglx/sprite/sglx_sprite_button.h>
#include <SDL3/SDL.h>
#include <chrono>
#include <filesystem>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <stdexcept>
#include <vector>
#include <memory>

namespace {
void Require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
class Fixture final : public ECSExecutionImage {
public:
    DWORD memberAddress, literalFunction, literalOffset, loopAddress;
    Fixture() {
        std::vector<uint8_t> code{0xff}; // Entry must be resolved by name, not zero.
        auto byte = [&](uint8_t b) { code.push_back(b); };
        auto word = [&](uint32_t v) { for (int i=0;i<4;++i) byte(uint8_t(v>>(8*i))); };
        auto text = [&](const char* s) {
            word(uint32_t(std::strlen(s)));
            while (*s) { byte(uint8_t(*s++)); byte(0); }
        };
        auto enter = [&](const char* name, bool receiver) {
            byte(4); text(name); word(receiver ? 1 : 0);
            if (receiver) { byte(1); text("this"); }
        };
        auto integer = [&](uint32_t v) { byte(2); byte(0); byte(4); word(v); };
        enter("main",false); integer(37); byte(9); byte(0);
        memberAddress=DWORD(code.size());
        enter("replace",true);
        byte(0); byte(2); byte(4); text("value");
        byte(2); byte(2); byte(6); text("value");
        integer(42); byte(3); byte(255); byte(1);
        byte(0); byte(2); byte(4); text("value");
        byte(9); byte(1);
        literalFunction=DWORD(code.size());
        enter("line",false);
        byte(2); byte(0); byte(6);
        literalOffset=DWORD(code.size());
        text("original"); byte(9); byte(0);
        auto* ctor=new FUNC_ENTRY{};
        ctor->dwAddress=DWORD(code.size());
        m_wstaFunc.SetAs(L"Config::Config",ctor);
        enter("Config::Config",true);
        byte(0); byte(2); byte(4); text("volume");
        byte(2); byte(2); byte(6); text("volume");
        byte(2); byte(4); byte(4); word(1); // later shared constant
        byte(3); byte(255); byte(1); byte(9); byte(1);
        loopAddress=DWORD(code.size());
        byte(6);word(0xfffffffb); // cooperative backward jump until the host cancels
        std::memcpy(m_bufImage.PutBuffer(code.size()),code.data(),code.size());
        m_bufImage.Flush(code.size());
        m_pImage=static_cast<BYTE*>(m_bufImage.ModifyBuffer(0,code.size()));
        m_dwImageSize=DWORD(code.size());
        m_exiHeader.fnEntryPoint=1;
        auto* entry=new FUNC_ENTRY{};
        entry->dwAddress=1;
        m_wstaFunc.SetAs(L"main",entry);
    }
};
uint64_t Read64(const uint8_t* p) {
    uint64_t value=0;
    for(unsigned i=0;i<8;++i) value|=uint64_t(p[i])<<(8*i);
    return value;
}
std::vector<uint8_t> WithoutHeader(const EMemoryFile& file) {
    const auto* bytes=static_cast<const uint8_t*>(file.GetBuffer());
    std::vector<uint8_t> result(bytes,bytes+64);
    for(size_t p=64;p<file.GetLength();) {
        Require(file.GetLength()-p>=16,"fixture record header");
        const auto size=Read64(bytes+p+8);
        Require(size<=file.GetLength()-p-16,"fixture record length");
        if (std::memcmp(bytes+p,"header  ",8)) result.insert(result.end(),bytes+p,bytes+p+16+size);
        p+=16+size;
    }
    const auto size=uint64_t(result.size()-64);
    for(unsigned i=0;i<8;++i) result[56+i]=uint8_t(size>>(8*i));
    return result;
}
void CheckActivation(ECSContext& context) {
    ECSSprite sprite;
    auto call = [&](const wchar_t* name, ECSObject* value) {
        ECSObjArray<ECSObject> args;
        args.Add(new ECSReference(&sprite)); args.Add(value);
        int method = -1;
        Require(!sprite.GetFunction(context, method, name), "resolve activation method");
        Require(!sprite.CallFunction(context, method, args), "call activation method");
        context.delete_CSObject(context.PopObject());
    };
    call(L"SetBlendingEnvelope", new ECSInteger(256));
    call(L"BeginActivation", new ECSInteger(-1));
    Require(!sprite.NativeSprite().IsAction() && sprite.NativeSprite().GetTransparency() == 0,
            "negative duration retains initial pose without starting a multi-day action");
    call(L"BeginActivation", new ECSInteger(0));
    Require(!sprite.NativeSprite().IsAction() && sprite.NativeSprite().GetTransparency() == 256,
            "zero duration reaches the final pose immediately");
    call(L"SetBlendingEnvelope", new ECSInteger(0));
    call(L"BeginActivation", new ECSInteger(100));
    sprite.NativeSprite().AdvanceTime(50);
    Require(sprite.NativeSprite().IsAction() && sprite.NativeSprite().GetTransparency() >= 120 &&
            sprite.NativeSprite().GetTransparency() <= 136, "positive duration still interpolates");
    auto* durations = new ECSArray;
    durations->m_varArray.Add(new ECSInteger(-1));
    call(L"BeginActivation", durations);
    Require(!sprite.NativeSprite().IsAction(), "signed array duration cancels the preceding action");
}
void CheckButtonView(ECSContext& context) {
    using Button=SakuraGL::SGLSpriteButton;
    ECSSprite sprite;
    Button button;
    button.SetID(L"btn");
    sprite.NativeSprite().AddChild(&button);
    struct Detach {
        ECSSprite& sprite; Button& button;
        ~Detach(){sprite.NativeSprite().DetachChild(&button);}
    } detach{sprite,button};
    auto query=[&](const wchar_t* id) {
        ECSObjArray<ECSObject> args;
        args.Add(new ECSReference(&sprite)); args.Add(new ECSString(id));
        int method=-1;
        Require(!sprite.GetFunction(context,method,L"GetButtonViewStyle"),"view style method");
        Require(!sprite.CallFunction(context,method,args),"view style query");
        auto* object=context.PopObject();
        INT64 value=-2;
        Require(object && !object->OperateInteger(value),"integer view status");
        context.delete_CSObject(object);
        return value;
    };
    Require(query(L"missing")==-1,"unknown button has no view");
    Button::ButtonStyle style;
    style.maskStatus=Button::flagNormal|Button::flagFocus;
    button.SetButtonStyle(style);
    button.SetButtonStatus(Button::statusFocus);
    Require(query(L"btn")==1,"hover view");
    button.SetEnable(false);
    Require(query(L"btn")==0,"unavailable disabled image uses normal view");
    style.maskStatus|=Button::flagDisabled;
    button.SetButtonStyle(style);
    button.SetEnable(true); button.SetEnable(false);
    Require(query(L"btn")==4,"disabled view uses legacy numbering");
}
void CheckPointerFormats(const EMemoryFile& encoded) {
    const auto* bytes=static_cast<const uint8_t*>(encoded.GetBuffer());
    ECSExecutionImage image;
    for(bool early : {true,false}) {
        std::vector<uint8_t> out(bytes,bytes+64);
        auto word=[&](uint32_t v){for(int i=0;i<4;++i)out.push_back(uint8_t(v>>(8*i)));};
        auto text=[&](const char* s){
            word(uint32_t(std::strlen(s)));
            while(*s){out.push_back(*s++);out.push_back(0);}
        };
        auto record=[&](const char* name,auto fill){
            out.insert(out.end(),name,name+8);
            auto pos=out.size();word(0);word(0);fill();
            for(int i=0;i<4;++i)out[pos+i]=uint8_t((out.size()-pos-8)>>(8*i));
        };
        record("header  ",[&]{
            word(1);word(64);word(257);word(0);word(4096);word(4096);
            word(0);word(UINT32_MAX);word(UINT32_MAX);
        });
        record("classinf",[&]{
            word(1);text("File");
            word(ECSTypeInfo::flagNativeObject);text("File");text("File");
            word(0);word(0);word(0); // parents, casts and member variables
            word(1);word(ECSTypeInfo::flagNativeObject);text("Read");text("File::Read");
            word(0);word(csvtInteger);word(0);word(0);
            word(2);word(0);word(csvtPointer);
            if(!early){word(csvtObject);out.push_back(0);word(UINT32_MAX);}
            word(0);word(csvtInteger);word(0);word(0);
            text("File");word(1);
            for(int i=0;i<9;++i)word(0);
            word(0);
        });
        record("global  ",[&]{
            word(2);text("value");word(csvtInteger64);
            if(!early){word(UINT32_MAX);word(UINT32_MAX);}
            word(37);word(0);
            text("next");word(csvtInteger);word(42);word(0);
        });
        for(int i=0;i<8;++i)out[56+i]=uint8_t(uint64_t(out.size()-64)>>(8*i));
        EMemoryFile file;
        Require(!file.Create(out.size())&&file.Write(out.data(),out.size())==out.size(),"pointer fixture");
        file.Seek(0,ESLFileObject::FromBegin);
        Require(!image.ReadExecution(file),"decode method and globals in both pointer formats");
        Require(image.UsesUntypedPointers()==early,"pointer format reset on image reuse");
        Require(image.GetClassInfoAt(0)->GetFunctionCount()==1,"File method aligned");
    }
}
void CheckCompact(const Fixture& fixture, const EMemoryFile& encoded) {
    // Build a two-word header and a shared constructor before its constant.
    auto base=WithoutHeader(encoded);
    std::vector<uint8_t> out(base.begin(),base.begin()+64);
    auto word=[&](uint32_t v){for(int i=0;i<4;++i)out.push_back(uint8_t(v>>(i*8)));};
    auto text=[&](std::u16string s){
        word(uint32_t(s.size()));
        for(auto c:s){out.push_back(uint8_t(c));out.push_back(uint8_t(c>>8));}
    };
    auto record=[&](const char* tag,auto fill){
        out.insert(out.end(),tag,tag+8);
        const auto start=out.size();
        word(0); word(0); fill();
        const auto size=uint64_t(out.size()-start-8);
        for(int i=0;i<8;++i)out[start+i]=uint8_t(size>>(8*i));
    };
    record("header  ",[&]{word(1);word(64);});
    for(size_t off=64;off<base.size();) {
        const auto end=off+16+Read64(base.data()+off+8);
        if(std::memcmp(base.data()+off,"data    ",8))
            out.insert(out.end(),base.begin()+off,base.begin()+end);
        off=end;
    }
    record("data    ",[&]{
        word(2);
        text(u"config");word(0x80000000u);word(0);text(u"Config");
        text(u"level");word(0x80000000u);word(4);word(89);word(0);
    });
    record("kengtext",[&]{
        word(4);word(48);word(0);word(0);
        word(fixture.literalOffset);word(48);
        word(fixture.literalOffset+1);word(UINT32_MAX);
        word(fixture.literalOffset+2);word(49);
        word(fixture.literalOffset);word(54);
        text(u"x");text(u"\ufeff中文");
    });
    for(int i=0;i<8;++i)out[56+i]=uint8_t(uint64_t(out.size()-64)>>(8*i));
    EMemoryFile file;
    Require(!file.Create(out.size()) && file.Write(out.data(),out.size())==out.size(),"compact file");
    file.Seek(0,ESLFileObject::FromBegin);
    ECSExecutionImage image;
    Require(!image.ReadExecution(file),"read compact image");
    uint32_t units=0;
    Require(!image.m_translations.Find(fixture.literalOffset+1,units) &&
            !image.m_translations.Find(fixture.literalOffset+2,units),"ignore invalid translation offsets");
    Require(!image.IsHeaderlessImage() && image.m_exiHeader.fnEntryPoint==1,"compact named entry");
    ECSContext context;
    Require(!context.InitializeContext(&image),"constructor reads a later constant");
    auto* config=ESLTypeCast<ECSStructure>(image.m_csgData.GetVariableAt(0));
    Require(config && config->GetMemberAsInt(L"volume",0)==89,"shared constant available during construction");
    ECSObjArray<ECSObject> args;
    Require(!context.CallFunction(fixture.literalFunction,args),"localized literal advances past source");
    auto* result=ESLTypeCast<ECSString>(context.GetReturnValue());
    Require(result && !std::wcscmp(result->m_varStr,L"中文"),"last valid translation wins");
    CheckButtonView(context);
    context.ReleaseContext(true);
}
void Exercise(ECSExecutionImage& image, DWORD member, bool legacy) {
    Require(image.IsHeaderlessImage()==legacy,"image format tracked across reads");
    Require(image.m_exiHeader.fnEntryPoint==1,"named entry preserves nonzero address");
    Require(image.m_exiHeader.fnStaticInitialize==UINT32_MAX,"no spurious static initializer");
    ECSContext context;
    Require(!context.InitializeContext(&image),"initialize fixture");
    ECSObjArray<ECSObject> args;
    Require(!context.CallFunction(image.m_exiHeader.fnEntryPoint,args),"call zero-argument main");
    INT64 value=0;
    Require(context.GetReturnValue() && !context.GetReturnValue()->OperateInteger(value) && value==37,
            "named main executes correct bytecode");
    ECSStructure object;
    args.Add(new ECSReference(&object));
    const auto error=context.CallFunction(member,args);
    Require(legacy ? !error : error!=eslErrSuccess,"duplicate member follows image format");
    Require(object.m_varArray.GetSize()==1 && object.GetMemberAsInt(L"value",-1)==(legacy ? 0 : 42),
            "replacement resets value in its original slot; modern declaration is rejected");
    args.RemoveAll();
    ECSStructure original;
    original.m_pwszTag = L"Bookmark";
    Require(!original.AddNewVariable(L"fSave", new ECSInteger(-1)), "bookmark flag");
    Require(!original.AddNewVariable(L"comment", new ECSString(L"saved text")), "bookmark comment");
    EMemoryFile saved;
    Require(!saved.Create(4096) && !original.Save(saved, context), "save dynamic members");
    saved.Seek(0, ESLFileObject::FromBegin);
    ECSStructure restored;
    Require(!restored.Load(saved, context), "load dynamic members");
    Require(restored.GetMemberAsInt(L"fSave", 0) == -1 && restored.FindVariableIndex(L"comment") == 1,
            "dynamic member names survive save/load");
    std::unique_ptr<ECSObject> copied(restored.Duplicate());
    Require(static_cast<ECSStructure*>(copied.get())->GetMemberAsInt(L"fSave", 0) == -1,
            "restored dynamic member names survive duplication");
    CheckActivation(context);
    context.ReleaseContext(true);
}
void CheckNestedForms() {
    class Skin : public LegacySkinManager {
    public:
        SSystem::SXMLDocument& Page(const wchar_t* id) {
            auto* form = new SSystem::SXMLDocument;
            form->SetTag(L"page"); form->SetAttributeAs(L"buffered", L"false");
            form->SetAttributeAs(L"id", id);
            m_ssoaForm.SetAs(id, form); return *form;
        }
    } skin;
    auto& leaf = skin.Page(L"leaf");
    auto* text = new SSystem::SXMLDocument;
    text->SetTag(L"static_text"); text->SetAttributeAs(L"id", L"label");
    text->SetAttributeAs(L"width", L"100"); text->SetAttributeAs(L"height", L"30");
    leaf.AddElement(text);
    auto add = [](SSystem::SXMLDocument& form, const wchar_t* style, const wchar_t* id) {
        auto* item = new SSystem::SXMLDocument;
        item->SetTag(L"object"); item->SetAttributeAs(L"style", style);
        item->SetAttributeAs(L"id", id); item->SetAttributeAs(L"x", L"24");
        form.AddElement(item);
    };
    auto& middle = skin.Page(L"middle"); add(middle, L"leaf", L"slot");
    auto& root = skin.Page(L"root"); add(root, L"middle", L"group");
    std::unique_ptr<SakuraGL::SGLSprite> sprite(skin.CreateFormedSprite(L"root"));
    Require(sprite && sprite->GetItemAs(L"group\\slot\\label"), "nested form controls retain ID paths");
    Require(!std::wcscmp(sprite->GetID(), L"root"), "form page retains its command ID prefix");
    Require(sprite->GetItemAs(L"group")->GetPosition().x == 24, "nested form position");
    auto& cycle = skin.Page(L"cycle"); add(cycle, L"cycle", L"recursive");
    std::unique_ptr<SakuraGL::SGLSprite> rejected(skin.CreateFormedSprite(L"cycle"));
    Require(!rejected, "cyclic skin references fail without unbounded recursion");
}
}
void Run() {
    struct Runtime {
        Runtime() { ECotophaScript::Initialize(0); }
        ~Runtime() { ECotophaScript::Release(); }
    } runtime;
        Fixture fixture;
        EMemoryFile encoded;
        Require(!encoded.Create(4096) && !fixture.WriteExecution(encoded),"serialize synthetic fixture");
        CheckPointerFormats(encoded);
        CheckCompact(fixture,encoded);
        const auto old=WithoutHeader(encoded);
        EMemoryFile legacy;
        Require(!legacy.Create(old.size()) && legacy.Write(old.data(),old.size())==old.size(),"write old fixture");
        legacy.Seek(0,ESLFileObject::FromBegin);
        ECSExecutionImage image;
        Require(!image.ReadExecution(legacy),"read headerless image");
        Exercise(image,fixture.memberAddress,true);
        encoded.Seek(0,ESLFileObject::FromBegin);
        Require(!image.ReadExecution(encoded),"read modern image into reused image");
        Require(!image.IsHeaderlessImage(), "rereading resets the format marker");
        encoded.Seek(0,ESLFileObject::FromBegin);
        ECSExecutionImage modern;
        Require(!modern.ReadExecution(encoded), "read modern fixture");
        Exercise(modern,fixture.memberAddress,false);
        ECSContext parent;
        Require(!parent.InitializeContext(&modern),"initialize worker test");
        {
            ECSThread first(parent),second(parent);
            ECSObjArray<ECSObject> args;
            Require(!first.BeginThread(fixture.loopAddress,args) && !second.BeginThread(fixture.loopAddress,args),
                    "start concurrent script threads");
            ECSThread::StopForShutdown(parent);
            Require(!first.IsThreadRunning()&&!second.IsThreadRunning(),"drain threads before releasing globals");
        }
        parent.ReleaseContext(true);
        CheckNestedForms();
        std::puts("headerless entry and member semantics: PASS");
}
int main() {
    if (!SDL_Init(0)) return 2;
    int result=0;
    bool initialized=false,created=false;
    std::filesystem::path root;
    try {
        namespace fs=std::filesystem;
        root=fs::temp_directory_path()/("entis-headerless-test-"+
            std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        created=fs::create_directory(root);
        Require(created,"create isolated fixture root");
        for(const char* part : {"assets","storage","local","game"}) fs::create_directory(root/part);
        study::platform::sdl::SystemPaths paths;
        paths.assetsRoot=(root/"assets").string(); paths.storageRoot=(root/"storage").string();
        paths.localRoot=(root/"local").string(); paths.gameRoot=(root/"game").string();
        Require(study::platform::sdl::ConfigureSystemPaths(paths),"configure fixture paths");
        SakuraGL::Initialize(); initialized=true;
        Run();
    } catch(const std::exception& e) { std::fprintf(stderr,"%s\n",e.what()); result=1; }
    if(initialized) SakuraGL::Finalize();
    SDL_Quit();
    if(created) std::filesystem::remove_all(root);
    return result;
}
