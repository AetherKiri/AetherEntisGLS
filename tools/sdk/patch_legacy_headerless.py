"""Preserve early Cotopha startup and dynamic-member semantics.

Natsu.exe: 0x4026e0 looks up main by name and supplies no arguments;
0x41b3a0 -> 0x4a1ee0 replaces an existing dynamic member in place.
Modern images retain the SDK's explicit entry and duplicate-member checks.
The compact header variant resolves main by name with one argument and
initializes shared values before constructors (0x402fd0, 0x42c110).
"""
from pathlib import Path


def replace(text, old, new):
    if text.count(old) != 1:
        raise ValueError('headerless Cotopha patch anchor: ' + old)
    return text.replace(old, new)


def patch_source(relative_path, text):
    name = Path(relative_path).name
    if name == 'glsscriptobj.h':
        start = text.index('\tconst ECSStrTagArray & operator = ( const ECSStrBufTagArray & array )')
        end = text.index('\n\t//', start)
        # LoadArray restores interned names in the base tag array. Copying only
        # the owned-string pool drops those names while retaining sorted indices.
        text = text[:start] + '''    const ECSStrTagArray& operator=(const ECSStrBufTagArray& array)
    {
        if (this == &array) return *this;
        RemoveAll();
        for (unsigned i = 0; i < array.GetSize(); ++i) Add(array.GetAt(i));
        return *this;
    }''' + text[end:]
    elif name == 'glscs_execution_image.h':
        text = '#include "csx_translations.h"\n' + text
        text = replace(text, 'virtual ~ECSExecutionImage( void ) ;',
                       'virtual ~ECSExecutionImage( void ) ;\n    entis::cotopha::Translations m_translations;')
        text = replace(text, '\tEWStrFuncEntryArray\tm_wstaFunc ;',
                       '    bool m_headerlessImage = false;\n    bool m_compactHeader = false;\n    bool m_untypedPointers = false;\n\tEWStrFuncEntryArray\tm_wstaFunc ;')
        text = replace(text, '\tDWORD * GetFunctionAddress(',
                       '    bool IsHeaderlessImage() const { return m_headerlessImage; }\n    bool UsesUntypedPointers() const { return m_untypedPointers; }\n\tDWORD * GetFunctionAddress(')
    elif name == 'glscs_execution_image.cpp':
        start = text.index('ESLError ECSExecutionImage::ReadExecution(')
        end = text.index('ESLError ECSExecutionImage::WriteExecution(', start)
        body = text[start:end]
        body = replace(body, '\tDeleteImage( ) ;', '\tDeleteImage( ) ;\n    m_headerlessImage = true;\n    m_compactHeader = false;\n    m_untypedPointers = false;\n    m_translations.Reset();')
        body = replace(body, '\t\tif ( idRec == *((UINT64*)"header  ") )\n\t\t{',
                       '\t\tif ( idRec == *((UINT64*)"header  ") )\n\t\t{\n            m_headerlessImage = false;\n            m_compactHeader = emcfile.GetLength() == 2 * sizeof(DWORD);')
        body = replace(body, '\t\telse if ( idRec == *((UINT64*)"image   ") )', '''        else if (!std::memcmp(&idRec, "kengtext", 8)) {
            // Optional translations never prevent loading the original image.
            m_translations.Read(emcfile);
        }
        else if ( idRec == *((UINT64*)"image   ") )''')
        # The two-word header only contains version and integer width. Its
        # startup resolves main by name but still supplies a command line.
        body = replace(body, '\temcfile.Close( ) ;', '''    if (m_headerlessImage || m_compactHeader) {
        m_exiHeader.nStackSize = m_exiHeader.nHeapSize = 0x1000;
        m_exiHeader.fnStaticInitialize = m_exiHeader.fnResumePrepare = UINT32_MAX;
        const auto* entry = GetFunctionAddress(L"main");
        m_exiHeader.fnEntryPoint = entry ? *entry : UINT32_MAX;
    }
\temcfile.Close( ) ;''')
        text = text[:start] + body + text[end:]
        # Both wire formats declare version 1 and a 64-bit integer base.
        # The built-in File::Read and File::Write signatures precede user
        # types. Older encoders omit all pointer details and integer masks
        # (ReadTypeObject at 0x47b8a0). Inspect the complete argument pair.
        start = text.index('ESLError ECSExecutionImage::ReadPrototypeInfo')
        end = text.index('ESLError ECSExecutionImage::ReadClassInfo', start)
        args = '\tfor ( DWORD i = 0; i < dwArgCount; i ++ )'
        body = replace(text[start:end], args, '''    if (!m_untypedPointers && (dwFlags & ECSTypeInfo::flagNativeObject) && dwArgCount == 2 &&
        (!EWideString::Compare(wstrGlobalName, L"File::Read") ||
         !EWideString::Compare(wstrGlobalName, L"File::Write"))) {
        const auto pos = file.GetPosition();
        const DWORD signature[] = {0, csvtPointer, 0, csvtInteger, 0, 0};
        DWORD pair[6];
        const auto count = file.Read(pair, sizeof(pair));
        if (file.Seek(pos, ESLFileObject::FromBegin) != pos) return eslErrGeneral;
        m_untypedPointers = count == sizeof(pair) && !std::memcmp(pair, signature, sizeof(pair));
    }
''' + args)
        text = text[:start] + body + text[end:]
        start = text.index('ESLError ECSExecutionImage::ReadTypeObject')
        end = text.index('ESLError ECSExecutionImage::ReadTypeInfo', start)
        body = replace(text[start:end], 'case\tcsvtPointer:', '''case csvtPointer:
        if (m_untypedPointers) {
            pObj = new ECSPointer;
            break;
        }''')
        body = replace(body, 'file.Read( &nMask, sizeof(INT64) ) ;',
                       'if (m_untypedPointers) nMask = -1; else file.Read( &nMask, sizeof(INT64) );')
        text = text[:start] + body + text[end:]
        # Early Cotopha reads the data table as values. Object constructors
        # can refer to later constants and to their own already-published slot.
        start = text.index('\tnCount = m_csgDataType.m_varArray.GetSize( ) ;', text.index('ESLError ECSExecutionImage::InitializeExecution('))
        end = text.index('\tnCount = m_csgGlobalType.m_varArray.GetSize( ) ;', start)
        body = replace(text[start:end], '\tm_csgData.m_staObjName.RemoveAll( ) ;', '''\tm_csgData.m_staObjName.RemoveAll( ) ;
    if (m_compactHeader) {
        for (i = 0; i < nCount; ++i) {
            ECSObject* type = m_csgDataType.m_varArray.GetAt(i);
            if (!type) return eslErrGeneral;
            ECSObject* value = type->Duplicate();
            if (!value) return eslErrGeneral;
            if (value->m_vtType == csvtReference)
                static_cast<ECSReference*>(value)->m_fNontemp = true;
            m_csgData.AddVariable(m_csgDataType.m_staObjName.GetAt(i), value);
        }
        for (i = 0; i < nCount; ++i) {
            ECSObject* type = m_csgDataType.m_varArray.GetAt(i);
            if (type->m_vtType != csvtObject || ESLTypeCast<ECSGlobal>(type)) continue;
            DWORD constructor = UINT32_MAX;
            ECSObject* instance = context.CreateObject(csvtObject, type->GetTypeName(), &constructor);
            if (!instance) return ESLErrorMsg("Cannot instantiate shared Cotopha object");
            m_csgData.m_varArray.SetAt(i, instance);
            if (constructor == UINT32_MAX) continue;
            ECSObjArray<ECSObject> args;
            args.Add(new ECSReference(instance));
            err = context.CallFunction(constructor, args);
            if (err || context.m_status != ECSContext::xsHalt) return err;
        }
    } else''')
        text = text[:start] + body + text[end:]
    elif name == 'glscs_context.cpp':
        # Only value literals are translated. Function, variable and label names
        # go through GetStringLiteralObject and must retain their original keys.
        start = text.index('void ECSContext::LoadStringLiteral(')
        text = text[:start] + replace(text[start:],
            'StudySteadyLegacyWire::DecodeUtf16(pImage + m_ip, dwLength, wstrBuf);',
            '''uint32_t units = 0;
            const auto* localized = m_pcsxi->m_translations.Find(m_ip - sizeof(DWORD), units);
            if (!localized || !StudySteadyLegacyWire::DecodeUtf16(localized, units, wstrBuf))
                StudySteadyLegacyWire::DecodeUtf16(pImage + m_ip, dwLength, wstrBuf);''')
        text = replace(text, '\t\terr = pThisStruct->AddNewVariable( *pwstrName, pNewObj ) ;', '''        const int previous = m_pcsxi->IsHeaderlessImage() && !pThisStruct->m_pClassInf
            ? pThisStruct->FindVariableIndex(*pwstrName) : -1;
        if (previous >= 0) {
            pThisStruct->m_varArray.SetAt(previous, pNewObj);
            err = eslErrSuccess;
        } else {
            err = pThisStruct->AddNewVariable(*pwstrName, pNewObj);
        }''')
        start = text.index('ESLError ECSContext::CallGlobalFunction(')
        end = text.index('FARPROC ECSContext::FindPluginedFunction(', start)
        body = text[start:end]
        body = replace(body, '\tAPI_ECS_FUNC\tapiCallFunc = GetImportNativeFunction( pwszFuncName ) ;', '''    // Early scripts issue an unqualified UpdateWindow() after waiting for
    // sprite activation. Win32 resolves the name from user32; portable hosts
    // explicitly refresh the game's screen instead of invoking a foreign ABI.
    if (m_pcsxi->IsHeaderlessImage() && !EWideString::Compare(pwszFuncName, L"UpdateWindow") &&
        m_arg.m_varArray.GetSize() == 0) {
        auto* screen = ESLTypeCast<ECSWindow>(ECSObject::GetEntity(m_pcsxi->GetGlobalObject(L"screen")));
        if (!screen) return ESLErrorMsg("UpdateWindow requires the game's screen Window");
        return PushObject(new ECSInteger(screen->GetWindow()->UpdateWindow()));
    }
\tAPI_ECS_FUNC\tapiCallFunc = GetImportNativeFunction( pwszFuncName ) ;''')
        text = text[:start] + body + text[end:]
    return text
