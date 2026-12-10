import * as matchers from '@testing-library/jest-dom/matchers';
import { beforeEach, expect } from 'vitest';

expect.extend(matchers);
// the tests speak English from the first paint (the app paints in the language of index.html, pt-BR)
beforeEach(() => (document.documentElement.lang = 'en'));
