CREATE TABLE ai_settings (
    singleton boolean PRIMARY KEY DEFAULT true CHECK (singleton),
    provider text NOT NULL CHECK (provider IN ('server','ollama','openai','gemini','openrouter')),
    model text NOT NULL CHECK (length(model) BETWEEN 1 AND 200),
    sealed_key text NOT NULL,
    CHECK ((sealed_key <> '') = (provider IN ('openai','gemini','openrouter')))
);
