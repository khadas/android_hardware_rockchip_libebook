#
# Copyright (C) 2024 Fuzhou Rockchip Electronics Co.Ltd.
#
# Modification based on code covered by the Apache License, Version 2.0 (the "License").
# You may not use this software except in compliance with the License.
# You may obtain a copy of the License at
#
#      http://www.apache.org/licenses/LICENSE-2.0
#
# THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS TO YOU ON AN "AS IS" BASIS
# AND ANY AND ALL WARRANTIES AND REPRESENTATIONS WITH RESPECT TO SUCH SOFTWARE, WHETHER EXPRESS,
# IMPLIED, STATUTORY OR OTHERWISE, INCLUDING WITHOUT LIMITATION, ANY IMPLIED WARRANTIES OF TITLE,
# NON-INFRINGEMENT, MERCHANTABILITY, SATISFACTROY QUALITY, ACCURACY OR FITNESS FOR A PARTICULAR
# PURPOSE ARE DISCLAIMED.
#
# IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
# SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING,BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE
# GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
# THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
# ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
#
# Copyright (C) 2015 The Android Open Source Project
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#      http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

ifeq ($(strip $(BUILD_WITH_RK_EBOOK)),true)

LOCAL_PATH := $(call my-dir)

include $(CLEAR_VARS)
LOCAL_MODULE_SUFFIX := .so
LOCAL_MODULE := librkcfa
LOCAL_MODULE_TAGS := optional
LOCAL_MODULE_CLASS := SHARED_LIBRARIES
LOCAL_PROPRIETARY_MODULE := true
LOCAL_SRC_FILES_arm := lib/rkcfa/Android/armeabi-v7a/librkcfa.so
LOCAL_32_BIT_ONLY := true
LOCAL_CHECK_ELF_FILES := false
include $(BUILD_PREBUILT)

ifeq (${TARGET_ARCH},arm64)
include $(CLEAR_VARS)
LOCAL_MODULE_SUFFIX := .so
LOCAL_MODULE := librkcfa
LOCAL_MODULE_TAGS := optional
LOCAL_MODULE_CLASS := SHARED_LIBRARIES
LOCAL_PROPRIETARY_MODULE := true
LOCAL_SRC_FILES_arm64 := lib/rkcfa/Android/arm64-v8a/librkcfa.so
LOCAL_CHECK_ELF_FILES := false
include $(BUILD_PREBUILT)
endif

include $(CLEAR_VARS)
LOCAL_MODULE_SUFFIX := .a
LOCAL_MODULE := librga
LOCAL_MODULE_TAGS := optional
LOCAL_MODULE_CLASS := STATIC_LIBRARIES
LOCAL_PROPRIETARY_MODULE := true
LOCAL_SRC_FILES_arm := lib/rga/Android/armeabi-v7a/librga.a
LOCAL_32_BIT_ONLY := true
LOCAL_CHECK_ELF_FILES := false
include $(BUILD_PREBUILT)

ifeq (${TARGET_ARCH},arm64)
include $(CLEAR_VARS)
LOCAL_MODULE_SUFFIX := .a
LOCAL_MODULE := librga
LOCAL_MODULE_TAGS := optional
LOCAL_MODULE_CLASS := STATIC_LIBRARIES
LOCAL_PROPRIETARY_MODULE := true
LOCAL_SRC_FILES_arm64 := lib/rga/Android/arm64-v8a/librga.a
LOCAL_CHECK_ELF_FILES := false
include $(BUILD_PREBUILT)
endif

include $(CLEAR_VARS)
LOCAL_MODULE := libebook
LOCAL_MODULE_CLASS := SHARED_LIBRARIES
LOCAL_MODULE_SUFFIX := .so
LOCAL_SHARED_LIBRARIES := \
  liblog \
  libz \
  librkcfa

LOCAL_STATIC_LIBRARIES := librga

LOCAL_SRC_FILES := \
  allocator/src/allocator/EBookAllocator.cpp \
  allocator/src/allocator/ion.c \
  allocator/src/buffer/EBookBuffer.cpp \
  allocator/src/buffer/EBookBufferQueue.cpp \
  src/EBookApi.cpp \
  src/EBook.cpp \
  src/EBookCtx.cpp \
  src/EBookImage.cpp \
  src/EBookBackend/EBookBackend.cpp \
  src/EBookBackend/EBookCvtCommit.cpp \
  src/sw-sync/sync.c \
  src/utils/autolock.cpp \
  src/utils/EBookDebug.cpp \
  src/utils/worker.cpp \
  src/utils/android_utils.cpp \
  src/utils/drm_utils.cpp \
  src/utils/utils.cpp \
  src/utils/Log.cpp \
  src/utils/Effect.cpp

LOCAL_C_INCLUDES := \
  $(LOCAL_PATH)/include \
  $(LOCAL_PATH)/allocator/include \
  $(LOCAL_PATH)/lib/rga/include \
  $(LOCAL_PATH)/lib/rkcfa/include

LOCAL_MODULE_TAGS := optional
LOCAL_PROPRIETARY_MODULE := true
LOCAL_CFLAGS += -Wno-unused-function -Wno-unused-parameter -Wno-unused-variable -Wno-unused-private-field
LOCAL_CHECK_ELF_FILES := false
LOCAL_MODULE_SUFFIX := .so
include $(BUILD_SHARED_LIBRARY)

subdir_makefiles=$(call first-makefiles-under,$(LOCAL_PATH))
$(foreach mk,$(subdir_makefiles),$(info including $(mk) ...)$(eval include $(mk)))

endif # BUILD_WITH_RK_EBOOK
