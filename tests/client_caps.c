/* cc -Iprotobuf-c -Iihslib/src tests/client_caps.c ihslib/src/protobuf/remoteplay.pb-c.c protobuf-c/protobuf-c/protobuf-c.c -o t && ./t > caps.bin
 * protoc -I ihslib/protobuf --decode=CStreamingClientCaps remoteplay.proto < caps.bin */
#include <stdio.h>
#include <assert.h>
#include "protobuf/remoteplay.pb-c.h"
int main(void) {
    static EStreamVideoCodec v[] = {k_EStreamVideoCodecHEVC, k_EStreamVideoCodecH264};
    CStreamingClientCaps c = CSTREAMING_CLIENT_CAPS__INIT; unsigned char b[256];
    assert(!protobuf_c_message_descriptor_get_field_by_name(&cstreaming_client_caps__descriptor, "nope"));
    for (unsigned i = 0; i < cstreaming_client_caps__descriptor.n_fields; i++) {
        const ProtobufCFieldDescriptor *f = &cstreaming_client_caps__descriptor.fields[i];
        assert(protobuf_c_message_descriptor_get_field_by_name(&cstreaming_client_caps__descriptor, f->name) == f);
        assert(protobuf_c_message_descriptor_get_field(&cstreaming_client_caps__descriptor, f->id) == f);
    }
    c.has_form_factor = 1; c.form_factor = 4; c.n_supported_video_codecs = 2; c.supported_video_codecs = v;
    size_t n = cstreaming_client_caps__pack(&c, b);
    CStreamingClientCaps *u = cstreaming_client_caps__unpack(NULL, n, b);
    assert(u && u->n_supported_video_codecs == 2 && u->supported_video_codecs[0] == 5 && u->supported_video_codecs[1] == 4 && !u->n_supported_audio_codecs);
    fwrite(b, 1, n, stdout); return 0;
}
