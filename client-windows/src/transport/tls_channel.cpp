#include "tls_channel.h"
#include <wincrypt.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <stdexcept>
namespace {
void securityCheck(SECURITY_STATUS status,const char* operation) {
    if (status<0) { char text[180]; sprintf_s(text,"%s (0x%08lX)",operation,static_cast<unsigned long>(status)); throw std::runtime_error(text); }
}
}
TlsChannel::~TlsChannel() { if(hasContext) DeleteSecurityContext(&context); if(hasCredentials) FreeCredentialsHandle(&credentials); }
bool TlsChannel::sendRaw(std::span<const unsigned char> bytes) {
    while(!bytes.empty()) { auto n=::send(socket,reinterpret_cast<const char*>(bytes.data()),static_cast<int>(bytes.size()),0); if(n<=0)return false; bytes=bytes.subspan(n); } return true;
}
bool TlsChannel::readEncrypted() {
    std::array<unsigned char,32768> buffer{};
    int n=recv(socket,reinterpret_cast<char*>(buffer.data()),static_cast<int>(buffer.size()),0);
    if(n<=0)return false;
    if(encrypted.size()+n>1024*1024)throw std::runtime_error("TLS record exceeds limit");
    encrypted.insert(encrypted.end(),buffer.begin(),buffer.begin()+n); return true;
}
void TlsChannel::handshake(const std::wstring& host) {
    SCHANNEL_CRED settings{}; settings.dwVersion=SCHANNEL_CRED_VERSION;
    settings.grbitEnabledProtocols=SP_PROT_TLS1_2_CLIENT;
    // The app validates a user-confirmed, pinned self-signed host certificate.
    // Schannel still performs all TLS protocol and signature verification.
    settings.dwFlags=SCH_CRED_MANUAL_CRED_VALIDATION|SCH_CRED_NO_DEFAULT_CREDS|SCH_USE_STRONG_CRYPTO;
    TimeStamp expiry;
    securityCheck(AcquireCredentialsHandleW(nullptr,const_cast<wchar_t*>(UNISP_NAME_W),SECPKG_CRED_OUTBOUND,nullptr,&settings,nullptr,nullptr,&credentials,&expiry),"TLS credentials"); hasCredentials=true;
    const ULONG flags=ISC_REQ_SEQUENCE_DETECT|ISC_REQ_REPLAY_DETECT|ISC_REQ_CONFIDENTIALITY|ISC_REQ_EXTENDED_ERROR|ISC_REQ_ALLOCATE_MEMORY|ISC_REQ_STREAM;
    bool first=true;
    for(;;) {
        SecBuffer inputBuffers[2]={{static_cast<ULONG>(encrypted.size()),SECBUFFER_TOKEN,encrypted.data()},{0,SECBUFFER_EMPTY,nullptr}};
        SecBufferDesc input{SECBUFFER_VERSION,2,inputBuffers};
        SecBuffer outputBuffer{0,SECBUFFER_TOKEN,nullptr}; SecBufferDesc output{SECBUFFER_VERSION,1,&outputBuffer}; ULONG attributes=0;
        auto status=InitializeSecurityContextW(&credentials,first?nullptr:&context,const_cast<wchar_t*>(host.c_str()),flags,0,SECURITY_NATIVE_DREP,first?nullptr:&input,0,&context,&output,&attributes,&expiry);
        if(status==SEC_E_OK || status==SEC_I_CONTINUE_NEEDED) hasContext=true;
        if(outputBuffer.pvBuffer) {
            bool sent=sendRaw({static_cast<unsigned char*>(outputBuffer.pvBuffer),outputBuffer.cbBuffer}); FreeContextBuffer(outputBuffer.pvBuffer);
            if(!sent)throw std::runtime_error("TLS handshake connection closed");
        }
        if(status==SEC_E_INCOMPLETE_MESSAGE) { if(!readEncrypted())throw std::runtime_error("Incomplete TLS handshake"); continue; }
        securityCheck(status,"TLS handshake failed");
        if(inputBuffers[1].BufferType==SECBUFFER_EXTRA && inputBuffers[1].cbBuffer) {
            std::vector<unsigned char> extra(encrypted.end()-inputBuffers[1].cbBuffer,encrypted.end()); encrypted=std::move(extra);
        } else encrypted.clear();
        first=false;
        if(status==SEC_E_OK)break;
        if(!readEncrypted())throw std::runtime_error("Host closed TLS handshake");
    }
    securityCheck(QueryContextAttributesW(&context,SECPKG_ATTR_STREAM_SIZES,&sizes),"TLS stream sizes");
}
std::string TlsChannel::fingerprint() const {
    PCCERT_CONTEXT certificate=nullptr;
    securityCheck(QueryContextAttributesW(const_cast<CtxtHandle*>(&context),SECPKG_ATTR_REMOTE_CERT_CONTEXT,&certificate),"Host certificate");
    if(!certificate)throw std::runtime_error("Host did not provide a certificate");
    if(CertVerifyTimeValidity(nullptr,certificate->pCertInfo)!=0) { CertFreeCertificateContext(certificate); throw std::runtime_error("Host certificate is outside its validity period"); }
    BYTE digest[32]{}; DWORD length=sizeof(digest);
    bool okay=CryptHashCertificate2(L"SHA256",0,nullptr,certificate->pbCertEncoded,certificate->cbCertEncoded,digest,&length)!=0;
    CertFreeCertificateContext(certificate);
    if(!okay)throw std::runtime_error("Cannot read host certificate fingerprint");
    std::string result; for(auto value:digest) { char hex[3]; sprintf_s(hex,"%02X",value); result+=hex; } return result;
}
bool TlsChannel::send(std::span<const unsigned char> bytes) {
    while(!bytes.empty()) {
        auto count=(std::min)(bytes.size(),size_t(sizes.cbMaximumMessage));
        std::vector<unsigned char> record(sizes.cbHeader+count+sizes.cbTrailer);
        memcpy(record.data()+sizes.cbHeader,bytes.data(),count);
        SecBuffer buffers[4]={{sizes.cbHeader,SECBUFFER_STREAM_HEADER,record.data()},{static_cast<ULONG>(count),SECBUFFER_DATA,record.data()+sizes.cbHeader},{sizes.cbTrailer,SECBUFFER_STREAM_TRAILER,record.data()+sizes.cbHeader+count},{0,SECBUFFER_EMPTY,nullptr}};
        SecBufferDesc description{SECBUFFER_VERSION,4,buffers};
        if(EncryptMessage(&context,0,&description,0)!=SEC_E_OK)return false;
        if(!sendRaw({record.data(),size_t(buffers[0].cbBuffer)+buffers[1].cbBuffer+buffers[2].cbBuffer}))return false;
        bytes=bytes.subspan(count);
    }
    return true;
}
bool TlsChannel::receive(void* output,size_t count) {
    auto destination=static_cast<unsigned char*>(output);
    while(count) {
        if(plainOffset<plain.size()) {
            auto copied=(std::min)(count,plain.size()-plainOffset); memcpy(destination,plain.data()+plainOffset,copied);
            plainOffset+=copied; destination+=copied; count-=copied; continue;
        }
        plain.clear(); plainOffset=0;
        if(encrypted.empty() && !readEncrypted())return false;
        SecBuffer buffers[4]={{static_cast<ULONG>(encrypted.size()),SECBUFFER_DATA,encrypted.data()},{0,SECBUFFER_EMPTY,nullptr},{0,SECBUFFER_EMPTY,nullptr},{0,SECBUFFER_EMPTY,nullptr}};
        SecBufferDesc description{SECBUFFER_VERSION,4,buffers};
        auto status=DecryptMessage(&context,&description,0,nullptr);
        if(status==SEC_E_INCOMPLETE_MESSAGE) { if(!readEncrypted())return false; continue; }
        if(status==SEC_I_CONTEXT_EXPIRED)return false;
        securityCheck(status,"TLS receive failed");
        for(const auto& buffer:buffers) if(buffer.BufferType==SECBUFFER_DATA && buffer.cbBuffer) {
            auto data=static_cast<unsigned char*>(buffer.pvBuffer); plain.insert(plain.end(),data,data+buffer.cbBuffer);
        }
        ULONG extra=0; for(const auto& buffer:buffers) if(buffer.BufferType==SECBUFFER_EXTRA)extra=buffer.cbBuffer;
        if(extra) { std::vector<unsigned char> rest(encrypted.end()-extra,encrypted.end()); encrypted=std::move(rest); }
        else encrypted.clear();
    }
    return true;
}
