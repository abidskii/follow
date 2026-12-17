-- Keep the existing provider and encrypted key intact during the upgrade.
ALTER TABLE ai_settings
    DROP CONSTRAINT ai_settings_provider_check,
    DROP CONSTRAINT ai_settings_check,
    ADD CONSTRAINT ai_settings_provider_check
        CHECK (provider IN ('server','ollama','openai','gemini','openrouter','groq')),
    ADD CONSTRAINT ai_settings_key_check
        CHECK ((sealed_key <> '') = (provider NOT IN ('server','ollama')));
