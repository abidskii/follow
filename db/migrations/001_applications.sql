CREATE DOMAIN application_status AS text CHECK (VALUE IN
    ('saved','applied','assessment','interview','rejected','offer','withdrawn'));

CREATE TABLE companies (
    id bigint GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    name varchar(255) NOT NULL CHECK (name <> '' AND name !~ '^[[:space:]]|[[:space:]]$')
);

CREATE TABLE applications (
    id bigint GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    company_id bigint NOT NULL REFERENCES companies(id),
    job_title varchar(255) NOT NULL CHECK (job_title <> '' AND job_title !~ '^[[:space:]]|[[:space:]]$'),
    location varchar(255),
    description text CHECK (length(description) <= 50000),
    job_url varchar(2048) CHECK (job_url ~* '^https?://[^/[:space:]?#]+[^[:space:]]*$'),
    status application_status NOT NULL DEFAULT 'saved',
    version integer NOT NULL DEFAULT 1 CHECK (version > 0),
    created_at timestamptz NOT NULL DEFAULT CURRENT_TIMESTAMP,
    updated_at timestamptz NOT NULL DEFAULT CURRENT_TIMESTAMP
);
CREATE INDEX applications_company_idx ON applications(company_id);
CREATE INDEX applications_updated_idx ON applications(updated_at, id);
CREATE INDEX applications_status_updated_idx ON applications(status, updated_at, id);

CREATE TABLE application_status_history (
    id bigint GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    application_id bigint NOT NULL REFERENCES applications(id) ON DELETE CASCADE,
    from_status application_status,
    to_status application_status NOT NULL,
    changed_at timestamptz NOT NULL DEFAULT CURRENT_TIMESTAMP,
    CHECK (from_status IS DISTINCT FROM to_status)
);
CREATE UNIQUE INDEX history_initial_idx ON application_status_history(application_id)
    WHERE from_status IS NULL;
CREATE INDEX history_timeline_idx ON application_status_history(application_id, changed_at, id);
