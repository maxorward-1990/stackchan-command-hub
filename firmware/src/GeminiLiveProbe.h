#include "TalkTouchPolicy.h"
#pragma once
#include "LiveModelPolicy.h"
#include "ReactionPolicy.h"
#include <Arduino.h>
#include <WebSocketsClient.h>
#include <ArduinoJson.h>
#include <M5Unified.h>
#include <M5StackChan.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include "GeminiToolBridge.h"
#include "EmotionController.h"
#include "ConversationStartPolicy.h"
#include "SearchHandoffPolicy.h"

class MemoryStore;

// Compile-only Gemini Live skeleton for StackChan-BSP-based firmware.
// Secrets are intentionally not embedded here. Tomorrow this should load
// Wi-Fi/API key/system prompt from SD/NVS, with redacted serial logs.
class GeminiLiveProbe {
 public:
  static constexpr int AUDIO_RING_BUFFERS = 64;  // v38: ~3 MiB PSRAM, absorbs hotspot jitter
  static constexpr size_t AUDIO_BUFFER_BYTES = 48 * 1024;

  bool begin(const char* api_key);
  bool connect();
  void disconnect(bool intentional = true, const char* finalEmotion = nullptr);
  void setToolBridge(GeminiToolBridge* bridge) { tool_bridge_ = bridge; }
  void setEmotionController(EmotionController* emotion) { emotion_ = emotion; }
  void setMemoryStore(MemoryStore* memory) { memory_ = memory; }
  void setSpeakerVolume(uint8_t volume) { speaker_volume_ = volume; }
  void setVadConfig(uint16_t prefixPaddingMs, uint16_t silenceDurationMs,
                    bool startSensitivityHigh, bool endSensitivityLow,
                    bool turnIncludesAllInput);
  uint16_t vadPrefixPaddingMs() const { return vad_prefix_padding_ms_; }
  uint16_t vadSilenceDurationMs() const { return vad_silence_duration_ms_; }
  bool vadStartSensitivityHigh() const { return vad_start_sensitivity_high_; }
  bool vadEndSensitivityLow() const { return vad_end_sensitivity_low_; }
  bool vadTurnIncludesAllInput() const { return vad_turn_includes_all_input_; }
  void setModel(const String& model) { if (model.length()) model_ = model; }
  const String& model() const { return model_; }
  void setVoiceName(const String& voiceName) { if (voiceName.length()) voice_name_ = voiceName; }
  void setSpeechLanguages(const String& languages) { speech_languages_ = languages; }
  const String& speechLanguages() const { return speech_languages_; }
  void setSystemPrompt(const String& systemPrompt) { system_prompt_ = systemPrompt; system_prompt_.trim(); }
  void setPersonaPrompt(const String& personaPrompt) { persona_prompt_ = personaPrompt; persona_prompt_.trim(); }
  void loop();
  void sendSetup();
  void sendTextTurn(const String& text);
  bool requestTextTurn(const String& text);
  bool sendImageTurn(const String& imageBase64, const String& prompt, bool turnComplete = true);
  void streamAudioDeltaBase64(const String& b64);
  bool isReady() const { return connected_ && setup_complete_; }
  bool isConnecting() const { return connect_requested_ && !setup_complete_; }
  bool isRecording() const { return realtime_recording_; }
  bool isSpeaking() const { return speaking_; }
  // v92: a reaction gesture or goodbye/error face is still pending (keeps the wake word from starting in between).
  bool reactionBusy() const { return !reaction_queue_.empty() || reaction_face_ms_ != 0; }
  // v107: only a queued reaction gesture holds the wake word; restoring the goodbye face afterwards does not
  bool reactionMotionPending() const { return !reaction_queue_.empty(); }
  bool warmIdle() const { return warm_idle_; }  // v86: connected but idle (mic off) after a turn
  bool continuousConversation() const { return continuous_conversation_; }
  bool isMicReadyForSpeech() const { return mic_ready_for_speech_; }
  uint16_t lastMicRms() const { return last_mic_rms_; }
  uint16_t lastMicPeak() const { return last_mic_peak_; }
  uint16_t turnPeakRms() const { return turn_peak_rms_; }
  uint32_t micChunksSent() const { return mic_chunks_sent_; }
  uint32_t micRecordFalseCount() const { return mic_record_false_count_; }
  uint32_t audioChunksPlayed() const { return audio_chunks_; }
  uint32_t audioChunksDropped() const { return audio_dropped_; }
  uint32_t audioBackpressureWaitMs() const { return audio_backpressure_wait_ms_; }
  uint32_t queuedAudioMs() const { return queuedAudioSamples() / 24; }
  uint32_t audioUnderruns() const { return audio_underruns_; }
  const String& lastError() const { return last_error_; }
  const String& lastTool() const { return last_tool_; }
  bool toolPending() const { return search_handoff_.waiting() || pending_search_id_.length() || pending_internet_id_.length() || motion_in_progress_ || queued_tools_.size(); }
  bool canInterrupt() const { return user_turn_end_pending_ || speaking_ || M5.Speaker.isPlaying(1) || audioFifoCount() || toolPending() || awaiting_reply_ms_; }
  void setContinuousConversation(bool enabled) { continuous_conversation_ = enabled; }
  bool requestConversationStart();
  void stopConversation();
  void requestInterrupt(const char* source = "api");
  bool pollTouchInterrupt();
  // v98: the latest screen press was taken by a speaking interrupt; the main loop must not also treat it as a tap/hold.
  bool screenTouchOwned() const { return speech_touch_.fired && (speech_touch_.down || speech_touch_.holding || interrupt_touch_consumed_); }
  void trackSpeechTouch(bool pressed);
  TalkTouchPolicy::SpeechTouch speech_touch_;
  int16_t speech_touch_x_ = 0, speech_touch_y_ = 0;
  bool end_hold_pending_ = false;
  bool consumeInterruptTouch() { bool value = interrupt_touch_consumed_; interrupt_touch_consumed_ = false; return value; }
  bool interrupt_touch_consumed_ = false;
  bool interrupt_pending_ = false;
  bool discard_audio_ = false;
  void requestSessionEnd(const String& reason = "");
  void startRealtimeRecord();
  void stopRealtimeRecord();
  // v29: user tapped to finish speaking; stop mic and ask Gemini to answer now.
  bool endUserTurn();
  void toggleRealtimeRecord();

 private:
  static constexpr int RT_REC_SAMPLE_RATE = 16000;
  static constexpr int RT_REC_SAMPLES = 2000;  // 0.125s at 16 kHz, copied from working realtime path.
  static constexpr uint32_t REALTIME_RECORD_TIMEOUT_MS = 30000;
  static constexpr uint32_t IDLE_DISCONNECT_MS = ConversationStartPolicy::warmMs;
  static constexpr uint32_t CONNECT_TIMEOUT_MS = 20000;
  static constexpr uint32_t CONTINUOUS_CONVERSATION_TIMEOUT_MS = 150000;
  static constexpr uint32_t CONTINUOUS_RECORD_WATCHDOG_MS = 2500;
  static constexpr uint32_t END_SESSION_GRACE_MS = 12000;

  WebSocketsClient ws_;
  // v38: ws_ is only touched by the core-0 network task (and connect/disconnect under ws_mutex_).
  struct WsMsg { WStype_t type; uint8_t* data; size_t len; };
  QueueHandle_t ws_in_ = nullptr, ws_out_ = nullptr;
  SemaphoreHandle_t ws_mutex_ = nullptr;
  TaskHandle_t ws_task_ = nullptr;
  volatile bool ws_run_ = false;
  volatile uint32_t ws_in_dropped_ = 0, ws_out_failed_ = 0;
  uint32_t ws_out_failed_seen_ = 0, ws_in_dropped_seen_ = 0;
  static void wsTask(void* arg);
  void processWsEvent(WStype_t type, uint8_t* payload, size_t length);
  void drainWsEvents();
  void clearWsQueues(bool processDisconnect);
  bool wsSend(const char* data, size_t len);
  bool wsSend(const String& s) { return wsSend(s.c_str(), s.length()); }
  uint8_t* audio_buf_[AUDIO_RING_BUFFERS] = {nullptr};
  int16_t* rec_buf_ = nullptr;
  ConversationStartPolicy::Queue input_queue_;
  uint32_t last_input_send_ms_ = 0;
  bool backlog_logged_ = false;
  uint32_t backlog_started_ms_ = 0;
  bool parallel_live_ = false;  // v97: Live reconnect started while the web search runs
  bool user_turn_end_pending_ = false;
  TalkTouchPolicy::SilenceTail turn_silence_tail_;
  bool warm_idle_ = false;
  uint32_t warm_started_ms_ = 0, touch_start_ms_ = 0;
  void drainInputAudio();
  void finishUserTurn();
  void enterWarmIdle();
  int next_audio_buf_ = 0;
  struct AudioFifoEntry { int buf; size_t samples; };
  AudioFifoEntry audio_fifo_[AUDIO_RING_BUFFERS] = {};
  int audio_fifo_head_ = 0, audio_fifo_tail_ = 0;
  int audioFifoCount() const { return (audio_fifo_tail_ - audio_fifo_head_ + AUDIO_RING_BUFFERS) % AUDIO_RING_BUFFERS; }
  void pumpAudio();
  size_t queuedAudioSamples() const;
  void handleToolCalls(JsonArray functionCalls);
  void dispatchQueuedTool();
  JsonDocument queued_tools_;
  // v92 owner reactions (Reactions/ReactionPolicy): per-turn flags, one pending gesture, timed face restore.
  bool reaction_heard_ = false, reaction_thinking_ = false, reaction_answered_ = false;
  uint32_t reaction_heard_ms_ = 0;
  ReactionPolicy::Queue reaction_queue_;
  uint32_t reaction_gesture_ms_ = 0, reaction_face_ms_ = 0;
  char reaction_restore_[12] = "";
  bool listen_after_motion_ = false;
  bool reaction_moving_ = false;  // a motion started by reactions is (or may be) running
  bool reactionsActive() const;
  void react(uint8_t event);
  void applyReaction(uint8_t event, const ReactionPolicy::Reaction& r, bool answerReactionMoving);
  // v102 reaction timing: "after" reactions wait for finishTurn(); "before" holds speech until the motion settled;
  // yes/no answers hold the first audio until the first transcribed word (bounded).
  struct DeferredReaction { uint8_t event; ReactionPolicy::Reaction r; };
  DeferredReaction reaction_after_[3] = {};
  uint8_t reaction_after_n_ = 0;
  bool speech_hold_ = false;
  uint32_t speech_hold_ms_ = 0, answer_wait_ms_ = 0;
  ReactionPolicy::Verdict answer_verdict_ = ReactionPolicy::Verdict::Pending;
  uint16_t session_turns_ = 0;  // finished turns in this conversation (follow_up from the second)
  bool answerVerdictReady();
  bool speechHeld();
  void resetReactionTurn();
  void serviceReactions();
  bool motion_in_progress_ = false;  // v96: Gemini already has its answer; mic/next tool wait for the motor
  bool goodbye_reacted_ = false;     // v96: goodbye reaction ran when end_session was requested
  uint32_t motion_started_ms_ = 0, motion_settled_ms_ = 0;
  uint32_t audio_prefill_started_ms_ = 0;
  uint32_t audio_underruns_ = 0;
  size_t audio_peak_samples_ = 0;
  size_t last_speaker_slots_ = 0;
  bool audio_prefilling_ = true;
  bool audio_restarting_ = false;
  bool connected_ = false;
  bool setup_complete_ = false;
  bool realtime_recording_ = false;
  bool speaking_ = false;
  bool continuous_conversation_ = false;
  bool configured_ = false;
  bool connect_requested_ = false;
  bool intentional_disconnect_ = false;
  bool pending_start_recording_ = false;
  bool pending_text_turn_ = false;
  bool resume_conversation_after_text_ = false;
  bool mic_ready_for_speech_ = false;
  bool listening_cue_pending_ = false;
  bool end_session_requested_ = false;
  String local_stop_text_;           // v106: input transcript of the current utterance (StopPhrasePolicy)
  uint32_t local_stop_check_ms_ = 0;  // v106: last transcript chunk; checked after kSettleMs
  bool local_stop_now_ = false;       // v106: Gemini's end_session confirmed the stop phrase: no settle wait
  uint32_t record_started_ms_ = 0;
  uint32_t last_activity_ms_ = 0;
  uint32_t connect_started_ms_ = 0;
  uint32_t stopped_recording_ms_ = 0;
  uint32_t end_session_requested_ms_ = 0;
  uint32_t audio_chunks_ = 0;
  uint32_t audio_dropped_ = 0;
  uint32_t audio_backpressure_wait_ms_ = 0;
  uint16_t last_mic_rms_ = 0;
  uint16_t turn_peak_rms_ = 0;      // loudest chunk since listening started (v30)
  uint32_t turn_started_ms_ = 0;    // when the request was sent, for [TID] timing lines
  bool first_audio_logged_ = false;
  String last_text_;               // v31: text turn kept for one retry
  bool text_turn_active_ = false;  // text sent, no audio/tool yet (touch locked)
  bool text_retry_done_ = false;
  uint16_t last_mic_peak_ = 0;
  uint32_t mic_chunks_sent_ = 0;
  uint32_t mic_record_false_count_ = 0;
  bool mic_capture_pending_ = false;
  int16_t* rec_slot_[2] = {nullptr, nullptr};  // v94: two queued captures (rec_buf_ = slot 0)
  uint16_t rec_slot_len_[2] = {0, 0};          // v95: samples requested per slot (1 s while connecting)
  uint8_t mic_queued_ = 0, mic_oldest_ = 0;
  uint32_t mic_ready_ms_ = 0, last_capture_done_ms_ = 0, capture_gap_max_ms_ = 0;
  uint32_t captured_ms_ = 0, last_mic_call_ms_ = 0, first_capture_ms_ = 0;
  bool large_captures_used_ = false;
  void resetMicQueue() { mic_queued_ = 0; mic_oldest_ = 0; mic_capture_pending_ = false; }
  bool serviceMicDuringSetup();
  bool turn_complete_pending_ = false;
  uint32_t mic_capture_started_ms_ = 0;
  uint32_t playback_drain_started_ms_ = 0;
  uint32_t pending_tool_started_ms_ = 0;
  uint32_t awaiting_reply_ms_ = 0;
  String last_error_, last_tool_;
  uint8_t* fragment_buffer_ = nullptr;
  size_t fragment_size_ = 0;
  uint8_t speaker_volume_ = 200;
  uint16_t vad_prefix_padding_ms_ = 800;
  uint16_t vad_silence_duration_ms_ = 900;
  bool vad_start_sensitivity_high_ = true;
  bool vad_end_sensitivity_low_ = true;
  bool vad_turn_includes_all_input_ = true;
  String api_key_storage_;
  String model_ = "models/gemini-3.1-flash-live-preview";
  // v117 (LiveModelPolicy): session resumption handle, async-tool turn guard, resume after a drop.
  char resume_handle_[LiveModelPolicy::handleMax + 1] = {};  // v118: fixed buffer, never a heap block that splits internal RAM
  uint32_t resume_handle_ms_ = 0;
  bool resume_sent_ = false;              // this connection's setup carried a handle
  bool resume_reconnect_pending_ = false; // loop() reconnects with the handle after an unexpected drop
  uint32_t last_auto_resume_ms_ = 0;
  uint32_t tool_response_ms_ = 0;         // last toolResponse sent, for holdSilentTurnComplete
  bool audio_since_tool_ = false;
  uint32_t async_wait_ms_ = 0;            // silent turnComplete held while the async answer is awaited
  bool resumeHandleUsable() const;
  String voice_name_ = "Puck";
  String speech_languages_ = "sv-en";
  String system_prompt_;
  String persona_prompt_;
  String intentional_disconnect_emotion_ = "neutral";
  String pending_text_;
  String pending_search_id_;
  String pending_search_name_;
  SearchHandoffPolicy::Gate search_handoff_;
  String handoff_query_;
  bool handoff_resume_voice_ = false;
  unsigned long handoff_queued_ms_ = 0;
  bool last_image_search_empty_ = false;  // v116: no repeated image searches after zero results  // v116: speech drains before an image handoff closes Live
  String handoff_tool_, handoff_args_;  // v99: Wikipedia/Commons handoff (search_handoff_.kind == Visual)
  uint8_t* handoff_packet_ = nullptr;
  size_t handoff_packet_size_ = 0;
  bool buildSearchAnswer(const String& result);
  void sendSearchAnswer();
  String pending_internet_id_;
  String pending_internet_name_;
  String transcript_output_buffer_;
  const char* api_key_ = nullptr;
  GeminiToolBridge* tool_bridge_ = nullptr;
  EmotionController* emotion_ = nullptr;
  MemoryStore* memory_ = nullptr;

  static GeminiLiveProbe* self_;
  static void wsEvent(WStype_t type, uint8_t* payload, size_t length);
  void handleMessage(uint8_t* payload, size_t length);
  void handleTranscription(JsonVariant serverContent);
  void appendOutputTranscriptChunk(const char* text);
  void flushOutputTranscript();
  void recordAndSendAudioChunk();
  void playListeningChirp();
  bool sendRealtimeAudioBase64(const String& b64);
  void finishTurn();
  void receiveFragment(uint8_t* payload, size_t length, bool first, bool final);
  String encodeBase64(const uint8_t* input, size_t size);
  int decodeBase64(const char* input, int size, char* output);
};
